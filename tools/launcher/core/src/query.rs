//! Ask a game server what it runs, the way the game's own server list does (`SerializeNetworkGameInfo`).

use std::io::{Read, Write};
use std::net::{Ipv6Addr, TcpStream, ToSocketAddrs};
use std::time::{Duration, Instant};

use crate::release::{SetId, hex};

const DEFAULT_PORT: u16 = 3979;
const PATIENCE: Duration = Duration::from_secs(5);

const SERVER_GAME_INFO: u8 = 6;
const CLIENT_GAME_INFO: u8 = 7;
const INFO_VERSION: u8 = 7;
const SETS_WITH_NAMES: u8 = 1;
const SETS_BY_INDEX: u8 = 2;

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum ServerState {
    /// The name in the address leads nowhere, as with no network at all.
    NotFound,
    /// Nothing answers at the address.
    Off,
    /// It answers, with no world running yet or the connection cut.
    Starting,
    Up(ServerInfo),
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ServerInfo {
    /// Stands still while the world is paused.
    pub ticks_played: u64,
    pub name: String,
    pub revision: String,
    pub sets: Vec<SetId>,
    pub companies: u8,
    pub companies_max: u8,
    pub players: u8,
    pub players_max: u8,
}

impl ServerInfo {
    pub fn same_game(&self, other: &Self) -> bool {
        self.revision == other.revision && self.sets == other.sets
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum BadAddress {
    /// The Game Coordinator's code for a game, which cannot be asked what it runs.
    InviteCode,
    Other,
}

/// The address in what someone pasted, as host with or without a port. None when there is nothing.
pub fn read_address(text: &str) -> Result<Option<String>, BadAddress> {
    let address = unwrapped(text);
    if address.is_empty() {
        return Ok(None);
    }
    if address.starts_with('+') {
        return Err(BadAddress::InviteCode);
    }
    if address.parse::<Ipv6Addr>().is_ok() {
        return Ok(Some(format!("[{address}]")));
    }
    let (host, port) = split_port(address).map_or((address, None), |(host, port)| (host, Some(port)));
    let is_port = |port: &str| port.parse::<u16>().is_ok_and(|number| number > 0) && !port.starts_with('+');
    if is_host(host) && port.is_none_or(is_port) { Ok(Some(address.to_owned())) } else { Err(BadAddress::Other) }
}

/// A friend's game in what someone pasted, by address or by the invite code that starts with a plus.
pub fn read_friend(text: &str) -> Option<String> {
    match read_address(text) {
        Ok(address) => address,
        Err(BadAddress::InviteCode) => {
            let code = unwrapped(text);
            let is_code = code.len() > 1 && code[1..].chars().all(|letter| letter.is_ascii_graphic());
            is_code.then(|| code.to_owned())
        }
        Err(BadAddress::Other) => None,
    }
}

/// Without what a chat leaves around a copied text, which also holds letters nobody sees.
fn unwrapped(text: &str) -> &str {
    text.trim_matches(|letter: char| letter.is_whitespace() || "\"'`<>\u{200b}\u{feff}".contains(letter))
}

fn is_host(host: &str) -> bool {
    if let Some(inside) = host.strip_prefix('[').and_then(|host| host.strip_suffix(']')) {
        return inside.parse::<Ipv6Addr>().is_ok();
    }
    let is_fine = |letter: char| letter.is_ascii_alphanumeric() || ".-_".contains(letter);
    host.starts_with(|letter: char| letter.is_ascii_alphanumeric()) && host.chars().all(is_fine)
}

/// An IPv6 address has colons of its own, so its port follows a `]`.
fn split_port(address: &str) -> Option<(&str, &str)> {
    address.rsplit_once(':').filter(|(host, _)| !host.contains(':') || host.ends_with(']'))
}

pub fn ask(address: &str) -> ServerState {
    let full = if split_port(address).is_some() { address.to_owned() } else { format!("{address}:{DEFAULT_PORT}") };
    let Ok(mut places) = full.to_socket_addrs() else {
        return ServerState::NotFound;
    };
    let Some(mut stream) = places.find_map(|place| TcpStream::connect_timeout(&place, PATIENCE).ok()) else {
        return ServerState::Off;
    };
    let asked = stream.set_write_timeout(Some(PATIENCE)).and_then(|()| stream.write_all(&[3, 0, CLIENT_GAME_INFO]));
    if asked.is_err() {
        return ServerState::Starting;
    }
    let packet = read_packet(&mut stream, Instant::now() + PATIENCE);
    packet.and_then(|packet| Reader { left: &packet }.info()).map_or(ServerState::Starting, ServerState::Up)
}

fn read_packet(stream: &mut TcpStream, until: Instant) -> Option<Vec<u8>> {
    let size_bytes = read_bytes(stream, 2, until)?;
    let size = u16::from_le_bytes(size_bytes.try_into().ok()?);
    read_bytes(stream, usize::from(size).checked_sub(2)?, until)
}

/// The time is for all of it, since a server can send a byte now and then for hours.
fn read_bytes(stream: &mut TcpStream, count: usize, until: Instant) -> Option<Vec<u8>> {
    let mut bytes = vec![0; count];
    let mut done = 0;
    while done < count {
        let left = until.checked_duration_since(Instant::now()).filter(|left| !left.is_zero())?;
        stream.set_read_timeout(Some(left)).ok()?;
        done += stream.read(&mut bytes[done..]).ok().filter(|&read| read > 0)?;
    }
    Some(bytes)
}

struct Reader<'a> {
    left: &'a [u8],
}

impl Reader<'_> {
    /// The fields in the order the game sends them. Only version 7 has been sent since the first release.
    fn info(mut self) -> Option<ServerInfo> {
        if self.byte()? != SERVER_GAME_INFO || self.byte()? != INFO_VERSION {
            return None;
        }
        let ticks_played = u64::from_le_bytes(self.bytes(8)?.try_into().ok()?);
        let set_format = self.byte()?;
        let _script_version = self.bytes(4)?;
        let _script_name = self.text()?;

        let mut sets = Vec::new();
        for _ in 0..self.byte()? {
            if set_format == SETS_BY_INDEX {
                return None;
            }
            let mut grfid = self.bytes(4)?.to_vec();
            grfid.reverse();
            let id = SetId { grfid: hex(&grfid).to_uppercase(), md5: hex(self.bytes(16)?).to_uppercase() };
            if set_format == SETS_WITH_NAMES {
                self.text()?;
            }
            sets.push(id);
        }

        let _dates = self.bytes(8)?;
        let companies_max = self.byte()?;
        let companies = self.byte()?;
        let _spectators_max = self.byte()?;
        let name = self.text()?;
        let revision = self.text()?;
        let _has_password = self.byte()?;
        let players_max = self.byte()?;
        let players = self.byte()?;
        Some(ServerInfo { ticks_played, name, revision, sets, companies, companies_max, players, players_max })
    }

    fn bytes(&mut self, count: usize) -> Option<&[u8]> {
        let (taken, left) = self.left.split_at_checked(count)?;
        self.left = left;
        Some(taken)
    }

    fn byte(&mut self) -> Option<u8> {
        Some(self.bytes(1)?[0])
    }

    fn text(&mut self) -> Option<String> {
        let end = self.left.iter().position(|&byte| byte == 0)?;
        let text = String::from_utf8_lossy(self.bytes(end)?).into_owned();
        self.byte()?;
        Some(text)
    }
}

#[cfg(test)]
mod tests {
    use std::net::TcpListener;
    use std::thread;

    use super::*;

    #[test]
    fn a_server_that_sends_a_byte_now_and_then_is_not_waited_for() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let mut stream = TcpStream::connect(listener.local_addr().unwrap()).unwrap();
        let (mut slow, _) = listener.accept().unwrap();
        thread::spawn(move || {
            let _ = slow.write_all(&[0xff, 0xff]);
            while slow.write_all(&[6]).is_ok() {
                thread::sleep(Duration::from_millis(50));
            }
        });
        let start = Instant::now();
        assert_eq!(read_packet(&mut stream, start + Duration::from_millis(300)), None);
        assert!(start.elapsed() < Duration::from_secs(2));
    }

    #[test]
    fn an_address_is_told_from_a_code_and_from_nonsense() {
        let fine = |text: &str| read_address(text).unwrap().unwrap();
        assert_eq!(fine(" play.example.net\n"), "play.example.net");
        assert_eq!(fine("10.0.0.5:3980"), "10.0.0.5:3980");
        assert_eq!(fine("[2001:db8::1]:3979"), "[2001:db8::1]:3979");
        assert_eq!(fine("2001:db8::1"), "[2001:db8::1]");
        assert_eq!(fine("`play.example.net:3979`"), "play.example.net:3979");
        assert_eq!(fine("\u{feff}<my_pc.local>\u{200b}"), "my_pc.local");
        assert_eq!(read_address("  "), Ok(None));
        assert_eq!(read_address("\"\""), Ok(None));
        assert_eq!(read_address("+Kq3xV8t"), Err(BadAddress::InviteCode));
        let wrong = [
            "my server",
            "http://example.net",
            "example.net:door",
            ":3979",
            "-X",
            "ana@example.net",
            "example.net:0",
            "example.net:+80",
            "example.net:70000",
            "example.net:",
            "[2001:db8::1",
            "[door]:3979",
            "a?b",
            "play…",
        ];
        for text in wrong {
            assert_eq!(read_address(text), Err(BadAddress::Other), "{text}");
        }
    }

    #[test]
    fn a_friends_game_is_an_address_or_a_code() {
        assert_eq!(read_friend(" `+Kq3xV8t` ").as_deref(), Some("+Kq3xV8t"));
        assert_eq!(read_friend("203.0.113.31").as_deref(), Some("203.0.113.31"));
        for text in ["", "+", "+Kq3 xV8t", "my server"] {
            assert_eq!(read_friend(text), None, "{text}");
        }
    }

    #[test]
    fn a_name_that_leads_nowhere_is_told_from_a_server_that_is_off() {
        assert_eq!(ask("nowhere.invalid"), ServerState::NotFound);
        let closed = std::net::TcpListener::bind("127.0.0.1:0").unwrap().local_addr().unwrap();
        assert_eq!(ask(&closed.to_string()), ServerState::Off);
    }
}
