// process module: runs only the commands declared in
// modules.process.commands of tureen.json. There is no shell. Each
// template item is a literal, a typed value the page fills in (enum, regex
// or path in the fs scope, checked after resolving symlinks), a repeated
// group or a zero-or-one block. The environment holds only the declared
// variables, the names listed in inheritEnv, and a small base environment.
//
// POSIX only (Linux and macOS). On Windows the operations return
// E_UNSUPPORTED (not implemented: CreateProcess with an explicit
// environment block and argument quoting).
#include <regex>

#include "std_modules.h"

#if !defined(_WIN32)
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <thread>

extern char **environ;
#endif

namespace tureen::mod {

#if defined(_WIN32)

void register_process(Runtime &rt, StdContext &) {
  for (const char *op : {"process.run", "process.spawn", "process.write", "process.kill"})
    rt.register_op(op, {}, [](Request &r) {
      r.responder.respond(Result::error(code::kUnsupported, "process is not implemented on Windows"));
    });
}

#else

namespace fs = std::filesystem;

namespace {

constexpr size_t kMaxOutput = 16u << 20;
constexpr size_t kMaxSpawnedPerWindow = 32;
// Caller-supplied arguments: total argv entries (including argv[0]), one
// argument, and the total bytes of all arguments.
constexpr size_t kMaxArgv = 1024;
constexpr size_t kMaxArgBytes = 8192;
constexpr size_t kMaxArgvBytes = 1u << 20;
constexpr size_t kMaxGroupRows = 128;  // also the default and the manifest maximum

struct Prepared {
  std::string program;
  std::vector<std::string> argv, envp;
  std::string cwd;
  std::string stdout_file;  // empty: capture stdout
};

// Builds argv and the environment of a declared command, or responds with
// an error and returns nullopt.
std::optional<Prepared> prepare(Runtime &rt, Request &r, const StdContext &ctx) {
  const std::string &name = r.args.get("command")->text();
  auto it = ctx.config.commands.find(name);
  if (it == ctx.config.commands.end()) {
    r.responder.respond(Result::error(code::kNotFound, "no command \"" + name + "\" in modules.process.commands"));
    return std::nullopt;
  }
  const ModuleConfig::Command &c = it->second;
  std::vector<std::string> given;
  if (const json::Value *a = r.args.get("args"))
    for (const auto &x : a->items()) given.push_back(x.text());

  // Scalar arguments fill the top-level typed items in template order; group
  // and block rows fill their own item templates.
  size_t vars = 0;
  std::map<std::string, const ModuleConfig::Arg *> groups, blocks;
  for (const auto &a : c.args) {
    if (a.kind == ModuleConfig::Arg::Kind::Group) groups[a.name] = &a;
    else if (a.kind == ModuleConfig::Arg::Kind::Block) blocks[a.name] = &a;
    else if (a.kind != ModuleConfig::Arg::Kind::Literal) vars++;
  }
  if (given.size() != vars) {
    r.responder.respond(Result::error(code::kInvalidArgument,
                                      "command \"" + name + "\" takes " + std::to_string(vars) +
                                          " scalar arguments and named groups and blocks"));
    return std::nullopt;
  }

  std::map<std::string, const json::Value *> rows, block_rows;
  if (const json::Value *g = r.args.get("groups")) {
    if (!g->is_object()) {
      r.responder.respond(Result::error(code::kInvalidArgument, "groups: expected an object"));
      return std::nullopt;
    }
    for (const auto &kv : g->fields()) {
      if (!groups.count(kv.first)) {
        r.responder.respond(Result::error(code::kInvalidArgument, "groups." + kv.first + ": unknown group"));
        return std::nullopt;
      }
      if (!kv.second.is_array()) {
        r.responder.respond(Result::error(code::kInvalidArgument, "groups." + kv.first + ": expected an array of rows"));
        return std::nullopt;
      }
      rows[kv.first] = &kv.second;
    }
  }
  if (const json::Value *b = r.args.get("blocks")) {
    if (!b->is_object()) {
      r.responder.respond(Result::error(code::kInvalidArgument, "blocks: expected an object"));
      return std::nullopt;
    }
    for (const auto &kv : b->fields()) {
      if (!blocks.count(kv.first)) {
        r.responder.respond(Result::error(code::kInvalidArgument, "blocks." + kv.first + ": unknown block"));
        return std::nullopt;
      }
      if (!kv.second.is_array()) {
        r.responder.respond(Result::error(code::kInvalidArgument, "blocks." + kv.first + ": expected one row of values"));
        return std::nullopt;
      }
      block_rows[kv.first] = &kv.second;
    }
  }
  for (const auto &g : groups) {
    size_t count = rows.count(g.first) ? rows[g.first]->items().size() : 0;
    if (count < g.second->min || count > g.second->max || count > kMaxGroupRows) {
      r.responder.respond(Result::error(code::kInvalidArgument,
                                        "groups." + g.first + ": expected " + std::to_string(g.second->min) + " to " +
                                            std::to_string(g.second->max) + " rows"));
      return std::nullopt;
    }
  }
  for (const auto &b : blocks) {
    if (b.second->required && !block_rows.count(b.first)) {
      r.responder.respond(Result::error(code::kInvalidArgument, "blocks." + b.first + ": required"));
      return std::nullopt;
    }
  }
  size_t exclusive = 0;
  for (const auto &n : c.exclusive) exclusive += block_rows.count(n) ? 1 : 0;
  if (exclusive > 1) {
    std::string list;
    for (const auto &n : c.exclusive) list += (list.empty() ? "" : ", ") + n;
    r.responder.respond(Result::error(code::kInvalidArgument, "provide at most one of the blocks: " + list));
    return std::nullopt;
  }

  Prepared p;
  if (fs::u8path(c.program).is_absolute()) {
    p.program = c.program;
  } else {
    std::string path = env_utf8("PATH");
    for (size_t start = 0; start <= path.size();) {
      size_t end = path.find(':', start);
      if (end == std::string::npos) end = path.size();
      std::string dir = path.substr(start, end - start);
      start = end + 1;
      if (dir.empty() || dir[0] != '/') continue;  // relative PATH entries are ignored
      std::string cand = dir + "/" + c.program;
      if (::access(cand.c_str(), X_OK) == 0) {
        p.program = cand;
        break;
      }
    }
    if (p.program.empty()) {
      r.responder.respond(Result::error(code::kNotFound, "program \"" + c.program + "\" not found in PATH"));
      return std::nullopt;
    }
  }

  p.argv.push_back(p.program);
  size_t argc = 1, argv_bytes = p.program.size();
  auto add_arg = [&](const std::string &v, const std::string &where) -> bool {
    if (v.size() > kMaxArgBytes) {
      r.responder.respond(Result::error(code::kLimit, where + ": longer than " + std::to_string(kMaxArgBytes) + " bytes"));
      return false;
    }
    if (argc + 1 > kMaxArgv) {
      r.responder.respond(Result::error(code::kLimit, "the command takes more than " + std::to_string(kMaxArgv) +
                                                          " arguments"));
      return false;
    }
    if (argv_bytes + v.size() > kMaxArgvBytes) {
      r.responder.respond(Result::error(code::kLimit, "the arguments total more than 1 MiB"));
      return false;
    }
    p.argv.push_back(v);
    argc++;
    argv_bytes += v.size();
    return true;
  };
  // Validates one caller value against the template item. Path values return
  // the resolved path.
  auto value = [&](const ModuleConfig::Arg &a, const std::string &v,
                   const std::string &where) -> std::optional<std::string> {
    if (v.find('\0') != std::string::npos) {
      r.responder.respond(Result::error(code::kInvalidArgument, where + ": NUL byte"));
      return std::nullopt;
    }
    if (v.size() > kMaxArgBytes) {
      r.responder.respond(Result::error(code::kLimit, where + ": longer than " + std::to_string(kMaxArgBytes) + " bytes"));
      return std::nullopt;
    }
    if (a.kind == ModuleConfig::Arg::Kind::Enum) {
      bool ok = false;
      for (const auto &e : a.values) ok = ok || e == v;
      if (!ok) {
        r.responder.respond(Result::error(code::kInvalidArgument, where + ": not one of the declared values"));
        return std::nullopt;
      }
      return v;
    }
    if (a.kind == ModuleConfig::Arg::Kind::Regex) {
      bool ok = false;
      try {
        ok = std::regex_match(v, std::regex(a.value, std::regex::ECMAScript));
      } catch (const std::exception &) {
        ok = false;
      }
      if (!ok) {
        r.responder.respond(Result::error(code::kInvalidArgument, where + ": does not match " + a.value));
        return std::nullopt;
      }
      return v;
    }
    auto res = resolve_path(v);
    if (!res) {
      r.responder.respond(Result::error(code::kInvalidArgument, where + ": expected an absolute path"));
      return std::nullopt;
    }
    if (!allow_path(rt, r, a.write ? "fs:write" : "fs:read", *res)) return std::nullopt;
    return *res;
  };
  // Splices one row of a group or block at its template position.
  auto splice = [&](const ModuleConfig::Arg &container, size_t index, const json::Value &row) -> bool {
    std::string base = (container.kind == ModuleConfig::Arg::Kind::Group ? "groups." : "blocks.") + container.name;
    if (container.kind == ModuleConfig::Arg::Kind::Group) base += "[" + std::to_string(index) + "]";
    size_t width = 0;
    for (const auto &item : container.item) width += item.kind != ModuleConfig::Arg::Kind::Literal;
    if (!row.is_array() || row.items().size() != width) {
      r.responder.respond(Result::error(code::kInvalidArgument,
                                        base + ": expected " + std::to_string(width) + " values per row"));
      return false;
    }
    size_t vi = 0;
    for (const auto &item : container.item) {
      if (item.kind == ModuleConfig::Arg::Kind::Literal) {
        if (!add_arg(item.value, base)) return false;
        continue;
      }
      const json::Value &x = row.items()[vi];
      std::string where = base + "[" + std::to_string(vi) + "]";
      if (!x.is_string()) {
        r.responder.respond(Result::error(code::kInvalidArgument, where + ": expected a string"));
        return false;
      }
      auto v = value(item, x.text(), where);
      if (!v) return false;
      if (!add_arg(*v, where)) return false;
      vi++;
    }
    return true;
  };

  size_t gi = 0;
  for (const auto &a : c.args) {
    if (a.kind == ModuleConfig::Arg::Kind::Literal) {
      if (!add_arg(a.value, "template")) return std::nullopt;
      continue;
    }
    if (a.kind == ModuleConfig::Arg::Kind::Group) {
      auto ri = rows.find(a.name);
      if (ri == rows.end()) continue;
      for (size_t k = 0; k < ri->second->items().size(); k++)
        if (!splice(a, k, ri->second->items()[k])) return std::nullopt;
      continue;
    }
    if (a.kind == ModuleConfig::Arg::Kind::Block) {
      auto bi = block_rows.find(a.name);
      if (bi == block_rows.end()) continue;
      if (!splice(a, 0, *bi->second)) return std::nullopt;
      continue;
    }
    std::string where = "args[" + std::to_string(gi) + "]";
    auto v = value(a, given[gi], where);
    gi++;
    if (!v) return std::nullopt;
    if (!add_arg(*v, where)) return std::nullopt;
  }
  if (const json::Value *of = r.args.get("stdoutFile")) {
    const std::string &raw = of->text();
    auto res = resolve_path(raw);
    if (!res) {
      r.responder.respond(Result::error(code::kInvalidArgument, "stdoutFile: expected an absolute path"));
      return std::nullopt;
    }
    if (!allow_path(rt, r, "fs:write", *res)) return std::nullopt;
    p.stdout_file = *res;
  }

  // One entry per name: declared env wins over inherited names, and a small
  // base environment covers the usual system variables. PATH is not added.
  std::map<std::string, std::string> env;
  for (const auto &n : c.inherit_env)
    if (!c.env.count(n))
      if (const char *v = std::getenv(n.c_str())) env[n] = v;
  for (const auto &kv : c.env) env[kv.first] = kv.second;
  for (const char *n : {"HOME", "TMPDIR", "LANG", "LC_ALL"})
    if (!env.count(n))
      if (const char *v = std::getenv(n)) env[n] = v;
  for (const auto &kv : env) p.envp.push_back(kv.first + "=" + kv.second);
  p.cwd = c.cwd.empty() ? ctx.dirs.app_data : c.cwd;
  if (c.cwd.empty()) {
    std::error_code ec;  // the app data directory may not exist yet
    fs::create_directories(fs::u8path(p.cwd), ec);
  }
  return p;
}

struct Child {
  pid_t pid = -1;
  int in = -1, out = -1, err = -1;
};

int pipe_cloexec(int fds[2]) {
#if defined(__linux__)
  return ::pipe2(fds, O_CLOEXEC);
#else
  if (::pipe(fds) != 0) return -1;
  ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
  ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);
  return 0;
#endif
}

// EPIPE is an ordinary child exit, not a reason to terminate the host.
ssize_t write_pipe(int fd, const char *data, size_t size) {
#if defined(F_SETNOSIGPIPE)
  // macOS: the write may raise SIGPIPE on the process, not on this thread.
  ::fcntl(fd, F_SETNOSIGPIPE, 1);
#endif
  sigset_t mask, old, pending;
  sigemptyset(&mask);
  sigaddset(&mask, SIGPIPE);
  int e = pthread_sigmask(SIG_BLOCK, &mask, &old);
  if (e) { errno = e; return -1; }
  sigpending(&pending);
  bool already_pending = sigismember(&pending, SIGPIPE);
  ssize_t n = ::write(fd, data, size);
  e = errno;
  if (n < 0 && e == EPIPE && !already_pending) {
    sigpending(&pending);
    if (sigismember(&pending, SIGPIPE)) {
      int sig;
      sigwait(&mask, &sig);
    }
  }
  pthread_sigmask(SIG_SETMASK, &old, nullptr);
  errno = e;
  return n;
}

// posix_spawn with pipes and a new process group. Returns errno or 0.
// With p.stdout_file set, stdout goes to that file and c.out stays -1.
int start(const Prepared &p, Child &c, bool want_stdin) {
  const bool to_file = !p.stdout_file.empty();
  int pin[2] = {-1, -1}, pout[2] = {-1, -1}, perr[2] = {-1, -1};
  auto close_all = [&] {
    for (int fd : {pin[0], pin[1], pout[0], pout[1], perr[0], perr[1]})
      if (fd >= 0) ::close(fd);
  };
  if (!to_file && pipe_cloexec(pout) != 0) return errno;
  if (pipe_cloexec(perr) != 0) {
    int e = errno;
    close_all();
    return e;
  }
  if (want_stdin && pipe_cloexec(pin) != 0) {
    int e = errno;
    close_all();
    return e;
  }
  int outfd = -1;
  bool existed = false;
  if (to_file) {
    // The scope check resolved the path; O_NOFOLLOW rejects a symlink swapped
    // in after it. stdout may hold binary or private output, so the file is
    // 0600 and an existing file is tightened to that as well.
    struct stat st {};
    existed = ::stat(p.stdout_file.c_str(), &st) == 0;
    outfd = ::open(p.stdout_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (outfd >= 0 && ::fchmod(outfd, 0600) != 0) {
      int e = errno;
      ::close(outfd);
      close_all();
      return e;
    }
    if (outfd < 0) {
      int e = errno;
      close_all();
      return e;
    }
  }
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  if (want_stdin) posix_spawn_file_actions_adddup2(&fa, pin[0], 0);
  else posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_adddup2(&fa, to_file ? outfd : pout[1], 1);
  posix_spawn_file_actions_adddup2(&fa, perr[1], 2);
  posix_spawnattr_t at;
  posix_spawnattr_init(&at);
  posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
  posix_spawnattr_setpgroup(&at, 0);
  sigset_t none, all;
  sigemptyset(&none);
  sigfillset(&all);
  posix_spawnattr_setsigmask(&at, &none);
  posix_spawnattr_setsigdefault(&at, &all);
  std::vector<char *> argv, envp;
  for (const auto &a : p.argv) argv.push_back(const_cast<char *>(a.c_str()));
  argv.push_back(nullptr);
  for (const auto &e : p.envp) envp.push_back(const_cast<char *>(e.c_str()));
  envp.push_back(nullptr);
  // The working directory needs posix_spawn_file_actions_addchdir_np (macOS,
  // and glibc 2.29 or newer). Elsewhere the child starts in the runtime's
  // working directory. macOS 26 renamed the call, but older SDKs only have the
  // _np spelling, so it stays.
#if defined(__APPLE__) || (defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 29)))
  if (!p.cwd.empty()) {
#if defined(__APPLE__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
    posix_spawn_file_actions_addchdir_np(&fa, p.cwd.c_str());
#if defined(__APPLE__)
#pragma clang diagnostic pop
#endif
  }
#endif
  pid_t pid = -1;
  int rc = posix_spawn(&pid, p.program.c_str(), &fa, &at, argv.data(), envp.data());
  posix_spawn_file_actions_destroy(&fa);
  posix_spawnattr_destroy(&at);
  if (!to_file) ::close(pout[1]);
  ::close(perr[1]);
  if (want_stdin) ::close(pin[0]);
  if (outfd >= 0) ::close(outfd);
  if (rc != 0) {
    if (!to_file) ::close(pout[0]);
    ::close(perr[0]);
    if (want_stdin) ::close(pin[1]);
    // The file was created or truncated above; a failed spawn must not leave
    // a new empty file behind. An existing file is left in place: deleting a
    // path the caller already had would be worse than the truncation.
    if (to_file && !existed) ::unlink(p.stdout_file.c_str());
    return rc;
  }
  c.pid = pid;
  c.out = to_file ? -1 : pout[0];
  c.err = perr[0];
  c.in = want_stdin ? pin[1] : -1;
  return 0;
}

int exit_code(int status) { return WIFEXITED(status) ? WEXITSTATUS(status) : -1; }

std::string utf8_lossy(const std::string &s) {
  std::string out;
  out.reserve(s.size());
  size_t i = 0;
  while (i < s.size()) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    size_t n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : 99;
    bool ok = n != 99 && i + n < s.size();
    uint32_t cp = n == 0 ? c : n == 1 ? (c & 0x1f) : n == 2 ? (c & 0x0f) : (c & 0x07);
    for (size_t k = 1; ok && k <= n; k++) {
      unsigned char d = static_cast<unsigned char>(s[i + k]);
      ok = (d >> 6) == 2;
      cp = (cp << 6) | (d & 0x3f);
    }
    ok = ok && !((n == 1 && cp < 0x80) || (n == 2 && cp < 0x800) || (n == 3 && (cp < 0x10000 || cp > 0x10ffff)) ||
                 (cp >= 0xd800 && cp <= 0xdfff));
    if (ok) {
      out.append(s, i, n + 1);
      i += n + 1;
    } else {
      out += "\xEF\xBF\xBD";
      i++;
    }
  }
  return out;
}

struct Spawned {
  uint64_t handle = 0, window = 0;
  pid_t pid = -1;
  int in = -1;
  std::mutex mu;
  bool exited = false;  // reaped by the reader thread; guarded by mu
  std::atomic<unsigned> pending_output{0};
  ~Spawned() { if (in >= 0) ::close(in); }
};

struct ProcRegistry {
  std::map<uint64_t, std::shared_ptr<Spawned>> procs;
  uint64_t next = 1;
  ~ProcRegistry() {
    for (auto &kv : procs) {
      std::lock_guard<std::mutex> lock(kv.second->mu);
      if (!kv.second->exited) ::kill(-kv.second->pid, SIGKILL);
    }
  }
};

void kill_group(Spawned &s, int sig) {
  std::lock_guard<std::mutex> lock(s.mu);
  if (!s.exited) ::kill(-s.pid, sig);
}

}  // namespace

void register_process(Runtime &rt, StdContext &ctx) {
  rt.register_op("process.run", OpOptions{false, 3610000}, [&rt, &ctx](Request &r) {
    auto p = prepare(rt, r, ctx);
    if (!p) return;
    std::string input;
    bool has_input = false;
    if (const json::Value *s = r.args.get("stdin")) {
      input = s->text();
      has_input = true;
    }
    int64_t timeout_ms = 0;
    if (const json::Value *t = r.args.get("timeoutMs")) timeout_ms = t->as_int().value_or(0);
    Responder resp = r.responder;
    bool queued = rt.submit([p = std::move(*p), input, has_input, timeout_ms, resp] {
      Child c;
      if (int e = start(p, c, has_input)) return resp.respond(io_error("spawn", e));
      if (has_input) {
        // Small inputs fit the pipe buffer; larger ones are written as the
        // child reads, interleaved with draining its output below.
        ::fcntl(c.in, F_SETFL, O_NONBLOCK);
      }
      std::string out, err;
      bool timed_out = false, too_big = false;
      size_t in_off = 0;
      auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
      int status = 0;
      bool reaped = false;
      for (;;) {
        if (c.out < 0 && c.err < 0) {
          pid_t rc = ::waitpid(c.pid, &status, WNOHANG);
          if (rc == c.pid || (rc < 0 && errno != EINTR)) { reaped = true; break; }
        }
        if (has_input && c.in >= 0 && in_off == input.size()) {
          ::close(c.in);
          c.in = -1;
        }
        pollfd fds[3];
        nfds_t n = 0;
        if (c.out >= 0) fds[n++] = {c.out, POLLIN, 0};
        if (c.err >= 0) fds[n++] = {c.err, POLLIN, 0};
        if (c.in >= 0) fds[n++] = {c.in, POLLOUT, 0};
        int wait = 200;
        if (timeout_ms > 0) {
          auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
          if (left.count() <= 0) {
            timed_out = true;
            break;
          }
          wait = static_cast<int>(std::min<int64_t>(left.count(), 200));
        }
        if (resp.cancelled()) break;
        int rc = ::poll(fds, n, wait);
        if (rc < 0 && errno != EINTR) break;
        for (nfds_t i = 0; i < n && rc > 0; i++) {
          if (!fds[i].revents) continue;
          if (fds[i].fd == c.in) {
            ssize_t w = write_pipe(c.in, input.data() + in_off, std::min<size_t>(input.size() - in_off, 65536));
            if (w > 0) in_off += static_cast<size_t>(w);
            else if (w < 0 && errno != EAGAIN) {
              ::close(c.in);
              c.in = -1;
            }
            continue;
          }
          char buf[65536];
          ssize_t got = ::read(fds[i].fd, buf, sizeof buf);
          if (got <= 0) {
            if (got < 0 && errno == EINTR) continue;
            int &fd = fds[i].fd == c.out ? c.out : c.err;
            ::close(fd);
            fd = -1;
            continue;
          }
          std::string &dst = fds[i].fd == c.out ? out : err;
          dst.append(buf, static_cast<size_t>(got));
          if (dst.size() > kMaxOutput) too_big = true;
        }
        if (too_big) break;
      }
      bool killed = !reaped;
      if (killed) ::kill(-c.pid, SIGKILL);
      for (int fd : {c.in, c.out, c.err})
        if (fd >= 0) ::close(fd);
      while (!reaped && ::waitpid(c.pid, &status, 0) < 0 && errno == EINTR) {
      }
      if (too_big) return resp.respond(Result::error(code::kLimit, "the command wrote more than 16 MiB"));
      if (resp.cancelled()) return resp.respond(Result::error(code::kCancelled, "cancelled"));
      json::Value o = json::Value::object();
      o.set("code", json::Value::number(killed ? -1 : exit_code(status)));
      o.set("stdout", json::Value::string(p.stdout_file.empty() ? utf8_lossy(out) : ""));
      if (!p.stdout_file.empty()) o.set("stdoutFile", json::Value::string(p.stdout_file));
      o.set("stderr", json::Value::string(utf8_lossy(err)));
      o.set("timedOut", json::Value::boolean(timed_out));
      resp.respond(Result::ok(std::move(o)));
    });
    if (!queued) r.responder.respond(Result::error(code::kBusy, "the task queue is full"));
  });

  auto reg = std::make_shared<ProcRegistry>();
  rt.register_op("process.spawn", {}, [&rt, &ctx, reg](Request &r) {
    size_t mine = 0;
    for (const auto &kv : reg->procs) mine += kv.second->window == r.window_id;
    if (mine >= kMaxSpawnedPerWindow) {
      r.responder.respond(Result::error(code::kLimit, "at most 32 spawned processes per window"));
      return;
    }
    auto p = prepare(rt, r, ctx);
    if (!p) return;
    Child c;
    if (int e = start(*p, c, true)) {
      r.responder.respond(io_error("spawn", e));
      return;
    }
    auto s = std::make_shared<Spawned>();
    s->handle = reg->next++;
    s->window = r.window_id;
    s->pid = c.pid;
    s->in = c.in;
    reg->procs[s->handle] = s;
    Runtime *rtp = &rt;
    std::weak_ptr<ProcRegistry> wreg = reg;
    std::thread([rtp, wreg, s, out = c.out, err = c.err]() mutable {
      auto post = [&](const char *stream, std::string data) {
        // Backpressure a noisy child rather than queue unlimited GLib idle sources.
        while (s->pending_output.load() >= 4 && !wreg.expired())
          std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (wreg.expired()) return;
        json::Value p = json::Value::object();
        p.set("handle", json::Value::number(static_cast<int64_t>(s->handle)));
        p.set("stream", json::Value::string(stream));
        p.set("data", json::Value::string(utf8_lossy(data)));
        ++s->pending_output;
        if (!Runtime::post_main([rtp, wreg, s, p = std::move(p)] {
          --s->pending_output;
          if (!wreg.expired()) rtp->emit(s->window, "process.output", p, true);
        })) --s->pending_output;
      };
      while (out >= 0 || err >= 0) {
        pollfd fds[2];
        nfds_t n = 0;
        if (out >= 0) fds[n++] = {out, POLLIN, 0};
        if (err >= 0) fds[n++] = {err, POLLIN, 0};
        if (::poll(fds, n, -1) < 0) {
          if (errno == EINTR) continue;
          break;
        }
        for (nfds_t i = 0; i < n; i++) {
          if (!fds[i].revents) continue;
          char buf[65536];
          ssize_t got = ::read(fds[i].fd, buf, sizeof buf);
          bool is_out = fds[i].fd == out;
          if (got <= 0) {
            if (got < 0 && errno == EINTR) continue;
            ::close(fds[i].fd);
            (is_out ? out : err) = -1;
            continue;
          }
          post(is_out ? "stdout" : "stderr", std::string(buf, static_cast<size_t>(got)));
        }
      }
      int status = 0;
      siginfo_t info{};
      while (::waitid(P_PID, static_cast<id_t>(s->pid), &info, WEXITED | WNOWAIT) < 0 && errno == EINTR) {}
      {
        std::lock_guard<std::mutex> lock(s->mu);
        while (::waitpid(s->pid, &status, 0) < 0 && errno == EINTR) {}
        s->exited = true;
      }
      Runtime::post_main([rtp, wreg, s, code = exit_code(status)] {
        auto reg = wreg.lock();
        if (!reg) return;
        reg->procs.erase(s->handle);
        if (s->in >= 0) ::close(s->in);
        s->in = -1;
        json::Value p = json::Value::object();
        p.set("handle", json::Value::number(static_cast<int64_t>(s->handle)));
        p.set("code", json::Value::number(code));
        rtp->emit(s->window, "process.exit", p, true);
      });
    }).detach();
    r.responder.respond(Result::ok(json::Value::number(static_cast<int64_t>(s->handle))));
  });
  auto find = [reg](Request &r) -> std::shared_ptr<Spawned> {
    auto it = reg->procs.find(static_cast<uint64_t>(r.args.get("handle")->as_int().value_or(0)));
    if (it == reg->procs.end() || it->second->window != r.window_id) {
      r.responder.respond(Result::error(code::kNotFound, "no such process in this window"));
      return nullptr;
    }
    return it->second;
  };
  rt.register_op("process.write", {}, [find](Request &r) {
    auto s = find(r);
    if (!s) return;
    if (s->in < 0) {
      r.responder.respond(Result::error(code::kInvalidArgument, "standard input is closed"));
      return;
    }
    if (const json::Value *d = r.args.get("data")) {
      // Blocking write on the main thread is bounded by the message size
      // limit and the pipe buffer; a child that never reads blocks it, so
      // writes use a non-blocking descriptor and report E_BUSY instead.
      ::fcntl(s->in, F_SETFL, O_NONBLOCK);
      const std::string &t = d->text();
      long atomic_size = ::fpathconf(s->in, _PC_PIPE_BUF);
      if (atomic_size <= 0 || t.size() > static_cast<size_t>(atomic_size))
        return r.responder.respond(Result::error(code::kLimit, "write stdin in chunks of at most PIPE_BUF bytes"));
      ssize_t w = t.empty() ? 0 : write_pipe(s->in, t.data(), t.size());
      if (w < 0 && errno == EPIPE) return r.responder.respond(io_error("process stdin", EPIPE));
      if (w < 0 || static_cast<size_t>(w) != t.size()) {
        r.responder.respond(Result::error(code::kBusy, "the process is not reading its input fast enough"));
        return;
      }
    }
    const json::Value *cl = r.args.get("close");
    if (cl && cl->as_bool()) {
      ::close(s->in);
      s->in = -1;
    }
    r.responder.respond(Result::ok());
  });
  rt.register_op("process.kill", {}, [find](Request &r) {
    auto s = find(r);
    if (!s) return;
    int sig = SIGKILL;
    if (const json::Value *v = r.args.get("signal"))
      if (v->text() == "term") sig = SIGTERM;
    kill_group(*s, sig);
    r.responder.respond(Result::ok());
  });
  rt.on_window_closed([reg](uint64_t window) {
    for (auto &kv : reg->procs)
      if (kv.second->window == window) kill_group(*kv.second, SIGKILL);
  });
}

#endif

}  // namespace tureen::mod
