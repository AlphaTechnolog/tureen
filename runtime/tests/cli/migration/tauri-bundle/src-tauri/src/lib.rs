// Test fixture written for the Tureen migration tests (MIT).
use tauri::Emitter;

#[tauri::command]
fn render(input: String) -> Result<(), String> {
    let _ = input;
    let _ = tauri_plugin_shell::process::Command::new_sidecar("video-tools");
    Ok(())
}

fn spawn_named(name: &str) {
    let _ = tauri_plugin_shell::process::Command::new_sidecar(name);
}

pub fn run() {
    spawn_named("other");
    tauri::Builder::default()
        .plugin(tauri_plugin_opener::init())
        .plugin(tauri_plugin_window_state::Builder::default().build())
        .plugin(tauri_plugin_persisted_scope::init())
        .plugin(tauri_plugin_shell::init())
        .plugin(tauri_plugin_dialog::init())
        .plugin(tauri_plugin_fs::init())
        .plugin(tauri_plugin_http::init())
        .plugin(tauri_plugin_notification::init())
        .plugin(tauri_plugin_updater::Builder::new().build())
        .plugin(tauri_plugin_os::init())
        .plugin(tauri_plugin_process::init())
        .register_uri_scheme_protocol("media", |_ctx, req| {
            let path = std::path::PathBuf::from(req.uri().path());
            tauri::http::Response::new(std::fs::read(path).unwrap_or_default())
        })
        .register_uri_scheme_protocol("rpc", |_ctx, _req| {
            tauri::http::Response::new(b"ok".to_vec())
        })
        .setup(|app| {
            app.emit("ready", ()).ok();
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![render])
        .run(tauri::generate_context!())
        .expect("error while running tauri application");
}
