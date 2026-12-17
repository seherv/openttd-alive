//! Pack a staged release for upload. `tools/release/release.py` and the launcher's check call it.

use std::path::PathBuf;
use std::process::ExitCode;

use launcher_core::release::{Os, ProgramKind, ReleaseFacts, write_release};

const USAGE: &str = "release_pack STAGE OUT NUMBER REVISION LEVEL [launcher|server:linux|windows:FILE]...";

fn program(text: &str) -> Option<(ProgramKind, Os, PathBuf)> {
    let mut parts = text.splitn(3, ':');
    let kind = match parts.next()? {
        "launcher" => ProgramKind::Launcher,
        "server" => ProgramKind::Server,
        _ => return None,
    };
    let os = match parts.next()? {
        "linux" => Os::Linux,
        "windows" => Os::Windows,
        _ => return None,
    };
    Some((kind, os, parts.next()?.into()))
}

fn main() -> ExitCode {
    let arguments: Vec<String> = std::env::args().skip(1).collect();
    let [stage, out, number, revision, level, programs @ ..] = arguments.as_slice() else {
        eprintln!("{USAGE}");
        return ExitCode::FAILURE;
    };
    let programs = programs.iter().map(|text| program(text)).collect::<Option<Vec<_>>>();
    let (Ok(number), Ok(level), Some(programs)) = (number.parse(), level.parse(), programs) else {
        eprintln!("{USAGE}");
        return ExitCode::FAILURE;
    };
    let facts = ReleaseFacts { number, revision: revision.clone(), level };
    match write_release(stage.as_ref(), &programs, out.as_ref(), facts) {
        Ok(release) => {
            println!("release {number}: {} packs, {} sets", release.packs.len(), release.sets.len());
            ExitCode::SUCCESS
        }
        Err(error) => {
            eprintln!("{error}");
            ExitCode::FAILURE
        }
    }
}
