// Test fixture written for the Tureen migration tests (MIT).
use std::path::PathBuf;

pub fn resolve_tool(env_var: &str, name: &str) -> PathBuf {
    if let Ok(path) = std::env::var(env_var) {
        return PathBuf::from(path);
    }
    PathBuf::from(name)
}

pub fn ffmpeg() -> PathBuf {
    resolve_tool("TUREEN_FFMPEG", "ffmpeg")
}

pub fn ffprobe() -> PathBuf {
    resolve_tool("TUREEN_FFPROBE", "ffprobe")
}
