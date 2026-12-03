// Service dashboard for Ryzom Core
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

//! The running dashboards of this user. Each daemon writes a record while it runs, so a
//! client can list them and attach by number, title or id without knowing the ini path or
//! the working directory. A record whose endpoint no longer answers is a leftover of a
//! crashed daemon and is dropped when listing.
//!
//! The directory is shared with servdash_gui, which writes the same records and serves the
//! same protocol on its endpoint, so one list and one MCP server cover both tools.

use crate::ipc;
use crate::session::Session;
#[cfg(windows)]
use anyhow::Context;
use anyhow::{bail, Result};
use serde::{Deserialize, Serialize};
use std::path::PathBuf;
use std::time::{SystemTime, UNIX_EPOCH};

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct Record {
	pub id: String,
	pub ini_path: String,
	pub title: String,
	pub endpoint: String,
	pub pid: u32,
	pub started: u64,
	/// The dashboard tool that wrote the record: servdash_cli or servdash_gui.
	#[serde(default)]
	pub tool: String,
}

/// The folder of the records, %LOCALAPPDATA%\servdash\sessions, never another place; made when
/// create is set, None when it is missing (no dashboard ran yet).
#[cfg(windows)]
fn dir(create: bool) -> Result<Option<PathBuf>> {
	let dir = match std::env::var_os("LOCALAPPDATA") {
		Some(base) if !base.is_empty() => PathBuf::from(base).join("servdash").join("sessions"),
		_ => bail!(
			"LOCALAPPDATA is not set, so there is no registry of running dashboards (%LOCALAPPDATA%\\servdash\\sessions); it is never put elsewhere: run servdash_cli as a user with a profile, or set LOCALAPPDATA to the local application data folder of this user"
		),
	};
	if create {
		std::fs::create_dir_all(&dir).with_context(|| format!("cannot create the registry of running dashboards '{}'", dir.display()))?;
	} else if !dir.is_dir() {
		return Ok(None);
	}
	Ok(Some(dir))
}

/// The folder of the records, $XDG_RUNTIME_DIR/servdash.sessions, never another place: a folder of
/// this user with mode 0700, since the records name the endpoints the tools connect to. Made when
/// create is set, None when it is missing (no dashboard ran yet).
#[cfg(not(windows))]
fn dir(create: bool) -> Result<Option<PathBuf>> {
	let dir = crate::session::runtime_base()?.join("servdash.sessions");
	if !crate::session::check_private_dir(&dir, create)? {
		return Ok(None);
	}
	Ok(Some(dir))
}

pub fn register(session: &Session, title: &str) {
	let record = Record {
		id: session.id.clone(),
		ini_path: session.ini_path.to_string_lossy().to_string(),
		title: title.to_string(),
		endpoint: session.control_endpoint(),
		pid: std::process::id(),
		started: SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0),
		tool: crate::shard_lock::TOOL_NAME.to_string(),
	};
	let dir = match dir(true) {
		Ok(Some(dir)) => dir,
		Ok(None) => return,
		Err(e) => {
			crate::log::note(&format!("cannot register the dashboard: {:#}", e));
			return;
		}
	};
	match serde_json::to_vec_pretty(&record) {
		Ok(bytes) => {
			if let Err(e) = std::fs::write(dir.join(format!("{}.json", session.id)), bytes) {
				crate::log::note(&format!("cannot write the session record: {}", e));
			}
		}
		Err(e) => crate::log::note(&format!("cannot encode the session record: {}", e)),
	}
}

pub fn unregister(session: &Session) {
	if let Ok(Some(dir)) = dir(false) {
		let _ = std::fs::remove_file(dir.join(format!("{}.json", session.id)));
	}
}

/// Every record as it stands, without asking the endpoints; stale ones included. For a poll
/// that runs often, since each liveness check costs the daemon a client connection.
pub fn records() -> Result<Vec<Record>> {
	let mut records = Vec::new();
	let Some(dir) = dir(false)? else {
		return Ok(records);
	};
	let Ok(entries) = std::fs::read_dir(dir) else {
		return Ok(records);
	};
	for entry in entries.flatten() {
		let path = entry.path();
		if path.extension().and_then(|e| e.to_str()) != Some("json") {
			continue;
		}
		if let Some(record) = std::fs::read(&path).ok().and_then(|bytes| serde_json::from_slice::<Record>(&bytes).ok()) {
			records.push(record);
		}
	}
	records.sort_by_key(|r| (r.started, r.id.clone()));
	Ok(records)
}

/// The dashboards that answer right now, oldest first. A record whose endpoint nothing listens on
/// is a leftover of a dashboard that is gone, and is removed. One whose endpoint cannot be reached
/// otherwise (a dashboard of an elevated process, a listener that is refused) is said on stderr and
/// kept: its dashboard may well run.
pub async fn running() -> Result<Vec<Record>> {
	let mut records = Vec::new();
	let Some(dir) = dir(false)? else {
		return Ok(records);
	};
	let Ok(entries) = std::fs::read_dir(dir) else {
		return Ok(records);
	};
	for entry in entries.flatten() {
		let path = entry.path();
		if path.extension().and_then(|e| e.to_str()) != Some("json") {
			continue;
		}
		let record: Option<Record> = std::fs::read(&path).ok().and_then(|bytes| serde_json::from_slice(&bytes).ok());
		let Some(record) = record else {
			// not a record
			let _ = std::fs::remove_file(&path);
			continue;
		};
		// the process that listens there must be the one of the record, as nel_mcp checks its endpoints
		match ipc::connect_peer(&record.endpoint).await {
			Ok((_, pid)) if pid == record.pid => records.push(record),
			Ok((_, pid)) => eprintln!(
				"The dashboard '{}' ({}) cannot be reached: the process {} listens on '{}', not the process {} of its record",
				record.title, record.ini_path, pid, record.endpoint, record.pid
			),
			Err(e) if ipc::is_absent(&e) => {
				let _ = std::fs::remove_file(&path);
			}
			Err(e) => eprintln!("The dashboard '{}' ({}) cannot be reached: {}", record.title, record.ini_path, e),
		}
	}
	records.sort_by_key(|r| (r.started, r.id.clone()));
	Ok(records)
}

/// Finds a running dashboard by list number, id or id prefix, title, or ini path.
pub async fn resolve(selector: &str) -> Result<Record> {
	let records = running().await?;
	if records.is_empty() {
		bail!("no dashboard is running");
	}
	if let Ok(number) = selector.trim_start_matches('#').parse::<usize>() {
		if number >= 1 && number <= records.len() {
			return Ok(records[number - 1].clone());
		}
	}
	let lowered = selector.to_lowercase();
	let matches: Vec<&Record> = records
		.iter()
		.filter(|r| {
			r.id.starts_with(&lowered)
				|| r.title.to_lowercase() == lowered
				|| r.ini_path.to_lowercase() == lowered
				|| r.ini_path.to_lowercase().ends_with(&lowered)
		})
		.collect();
	match matches.len() {
		1 => Ok(matches[0].clone()),
		0 => bail!("no running dashboard matches '{}'; see --list", selector),
		_ => bail!("'{}' matches several running dashboards; see --list and use the number or the id", selector),
	}
}

pub fn print_list(records: &[Record]) {
	if records.is_empty() {
		println!("No dashboard is running.");
		return;
	}
	println!("  #  id                title                         tool          ini");
	for (i, r) in records.iter().enumerate() {
		let tool = if r.tool.is_empty() { "servdash_cli" } else { r.tool.as_str() };
		println!("{:>3}  {:<16}  {:<28}  {:<12}  {}", i + 1, r.id, r.title, tool, r.ini_path);
	}
}
