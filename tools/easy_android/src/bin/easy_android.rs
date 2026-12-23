use easy_android::packager;
use easy_android::util::ToolError;
use std::env;
use std::process;

fn main() {
    let args: Vec<String> = env::args().skip(1).collect();
    // Read once before spawning workers. Tools such as Gradle must not inherit signing passwords.
    let passwords = easy_android::signing::Passwords::read(false);
    env::remove_var("EASY_ANDROID_STORE_PASSWORD");
    env::remove_var("EASY_ANDROID_KEY_PASSWORD");
    if let Err(err) = packager::run_cli(&args, passwords) {
        match err {
            ToolError::ExitCode(code) => process::exit(code),
            ToolError::Message(msg) => {
                eprintln!("{msg}");
                process::exit(1);
            }
        }
    }
}
