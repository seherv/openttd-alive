//! `server.cfg`, the few settings a server's owner is likely to change.

use std::path::Path;

use launcher_core::Result;
use launcher_core::data::Data;
use launcher_core::error::At;
use launcher_core::ini::{Ini, quoted};

const FIRST: &str = "\
; Read each time openttd-alive-server starts. Everything else is in data/openttd.cfg.
[server]
name = openttd-alive

; Friends connect to this TCP port, so the firewall has to let it through.
port = 3979

; invite-only: friends join by address or by the invite code the server prints.
; public: the game's public server list shows it too.
; local: by address only.
visibility = invite-only

; yes: the world pauses while nobody is online. no: the clock keeps running.
pause_when_empty = yes
";

pub struct Settings {
    pub name: String,
    pub port: u16,
    visibility: String,
    pause_when_empty: bool,
}

impl Settings {
    /// Read the file, after writing it with the first values when there is none.
    pub fn read(path: &Path) -> Result<std::result::Result<Self, String>> {
        if !path.exists() {
            std::fs::write(path, FIRST).at(path)?;
        }
        Ok(Self::parse(&Ini::read(path)?))
    }

    fn parse(file: &Ini) -> std::result::Result<Self, String> {
        let defaults = Ini::parse(FIRST);
        let value = |key: &str| file.get("server", key).or_else(|| defaults.get("server", key)).unwrap_or_default();

        let port = value("port");
        let visibility = value("visibility");
        if !["invite-only", "public", "local"].contains(&visibility.as_str()) {
            return Err(format!("visibility is \"{visibility}\", and takes invite-only, public or local"));
        }
        let pause_when_empty = match value("pause_when_empty").as_str() {
            "yes" => true,
            "no" => false,
            other => return Err(format!("pause_when_empty is \"{other}\", and takes yes or no")),
        };
        Ok(Self {
            name: value("name").trim_matches('"').to_owned(),
            port: port
                .parse()
                .ok()
                .filter(|port| *port > 0)
                .ok_or_else(|| format!("port is \"{port}\", and takes 1 to 65535"))?,
            visibility,
            pause_when_empty,
        })
    }

    /// Put them in the game's own files.
    pub fn apply(&self, data: &Data) -> Result<()> {
        let port = self.port.to_string();
        data.set_owned(&[
            ("network", "server_port", &port),
            ("network", "server_game_type", &self.visibility),
            ("network", "min_active_clients", if self.pause_when_empty { "1" } else { "0" }),
            ("gui", "autosave_on_exit", "true"),
        ])?;
        data.set_private("server_name", &quoted(&self.name))?;
        data.set_private("client_name", &quoted(&self.name))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_wrong_value_is_named_and_a_missing_one_takes_the_first() {
        let parse =
            |text: &str| Settings::parse(&Ini::parse(text)).map(|settings| (settings.port, settings.pause_when_empty));
        assert_eq!(parse("[server]\nport = 4000\n"), Ok((4000, true)));
        assert_eq!(parse("[server]\npause_when_empty = no\n"), Ok((3979, false)));
        assert!(parse("[server]\nport = 70000\n").unwrap_err().contains("70000"));
        assert!(parse("[server]\npause_when_empty = maybe\n").unwrap_err().contains("maybe"));
    }
}
