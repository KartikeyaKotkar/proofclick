mod canberra;
mod text;
mod wayland;

use std::env;
use std::process::ExitCode;

fn main() -> ExitCode {
    let args: Vec<String> = env::args().skip(1).collect();
    if !args.is_empty() {
        if args.len() == 1 && args[0] == "--help" {
            println!("Usage: proofclick\nPlay a snap when Wayland clipboard text changes. Ctrl+C stops watching.");
            return ExitCode::SUCCESS;
        }
        eprintln!("Usage: proofclick [--help]");
        return ExitCode::from(2);
    }

    if unsafe { libc::prctl(libc::PR_SET_DUMPABLE, 0) } < 0 {
        eprintln!("proofclick: cannot initialize private clipboard processing.");
        return ExitCode::from(1);
    }

    let audio = match canberra::Audio::new() {
        Ok(a) => a,
        Err(msg) => {
            eprintln!("proofclick: {msg}");
            return ExitCode::from(1);
        }
    };

    let status = wayland::watch_clipboard(audio);
    ExitCode::from(status as u8)
}
