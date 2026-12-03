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

//! A session is one ini file. Its identity names the local endpoints the daemon listens on,
//! so a second `servdash_cli start_mainland.ini` finds the running daemon for that file.

use anyhow::{Context, Result};
use std::path::{Path, PathBuf};

#[derive(Clone, Debug)]
pub struct Session {
	/// Absolute path of the ini file.
	pub ini_path: PathBuf,
	/// Directory of the ini file; the daemon runs with it as working directory, like the Win32 tool.
	pub dir: PathBuf,
	/// Stable hash of the ini path.
	pub id: String,
	/// The endpoint a registry record gave, for a dashboard of another tool (servdash_gui) whose
	/// endpoint does not follow from the id.
	pub endpoint: Option<String>,
	/// The process of the dashboard a registry record gave, the one that must serve the endpoint.
	pub pid: Option<u32>,
	/// The folder of the Unix sockets, $XDG_RUNTIME_DIR/servdash_cli.<id>; empty on Windows.
	runtime_dir: PathBuf,
}

/// The folder the per-user folders of the tool go in: $XDG_RUNTIME_DIR, never another place. A folder
/// in /tmp would have a name another account can tell in advance, and make first.
#[cfg(all(not(windows), not(target_os = "macos")))]
pub fn runtime_base() -> Result<PathBuf> {
	match std::env::var_os("XDG_RUNTIME_DIR") {
		Some(base) if !base.is_empty() => Ok(PathBuf::from(base)),
		_ => anyhow::bail!(
			"XDG_RUNTIME_DIR is not set, so there is no folder of this user for the sockets of servdash_cli and the registry of running dashboards ($XDG_RUNTIME_DIR/servdash_cli.<id>, $XDG_RUNTIME_DIR/servdash.sessions); they are never put in /tmp, where another account could make them first: log in through a session that sets XDG_RUNTIME_DIR (pam_systemd), or set it to a folder of this user with mode 0700"
		),
	}
}

/// The folder the per-user folders of the tool go in on macOS, which has no XDG_RUNTIME_DIR: the
/// temporary folder of the user that the system gives (confstr _CS_DARWIN_USER_TEMP_DIR, the one
/// in /var/folders), never another place. The folders of the tool in it are checked as anywhere.
#[cfg(target_os = "macos")]
pub fn runtime_base() -> Result<PathBuf> {
	use std::os::unix::ffi::OsStringExt;
	let missing = |e: std::io::Error| {
		anyhow::anyhow!(
			"macOS does not give the temporary folder of this user (confstr _CS_DARWIN_USER_TEMP_DIR: {}), so there is no folder of this user for the sockets of servdash_cli and the registry of running dashboards; they are never put in /tmp, where another account could make them first: run servdash_cli in a session of the user that logged in",
			e
		)
	};
	let size = unsafe { libc::confstr(libc::_CS_DARWIN_USER_TEMP_DIR, std::ptr::null_mut(), 0) };
	if size == 0 {
		return Err(missing(std::io::Error::last_os_error()));
	}
	let mut buffer = vec![0u8; size];
	let written = unsafe { libc::confstr(libc::_CS_DARWIN_USER_TEMP_DIR, buffer.as_mut_ptr() as *mut libc::c_char, size) };
	if written == 0 || written > size {
		return Err(missing(std::io::Error::last_os_error()));
	}
	// without the terminating zero
	buffer.truncate(written - 1);
	Ok(PathBuf::from(std::ffi::OsString::from_vec(buffer)))
}

/// Checks that a folder is a real folder of this user that nobody else can enter (mode 0700, as
/// CCtrlRegistry of NeL checks its own), and makes it with that mode when it is missing and create
/// is set. False when it is missing and create is not set.
#[cfg(not(windows))]
pub fn check_private_dir(dir: &Path, create: bool) -> Result<bool> {
	use std::os::unix::fs::{DirBuilderExt, MetadataExt};
	let metadata = match std::fs::symlink_metadata(dir) {
		Ok(metadata) => metadata,
		Err(e) if e.kind() == std::io::ErrorKind::NotFound => {
			if !create {
				return Ok(false);
			}
			match std::fs::DirBuilder::new().mode(0o700).create(dir) {
				Err(e) if e.kind() != std::io::ErrorKind::AlreadyExists => return Err(e).with_context(|| format!("cannot create '{}'", dir.display())),
				_ => {}
			}
			std::fs::symlink_metadata(dir).with_context(|| format!("cannot read '{}'", dir.display()))?
		}
		Err(e) => return Err(e).with_context(|| format!("cannot read '{}'", dir.display())),
	};
	if !metadata.file_type().is_dir() || metadata.uid() != unsafe { libc::geteuid() } || metadata.mode() & 0o077 != 0 {
		anyhow::bail!(
			"'{}' must be a folder of this user with mode 0700, and it is not: another account may have made it first. Remove it (or chmod 700 it, if it is yours)",
			dir.display()
		);
	}
	Ok(true)
}

#[cfg(windows)]
fn runtime_dir_for(_id: &str) -> Result<PathBuf> {
	Ok(PathBuf::new())
}

#[cfg(not(windows))]
fn runtime_dir_for(id: &str) -> Result<PathBuf> {
	Ok(runtime_base()?.join(format!("servdash_cli.{}", id)))
}

fn fnv1a64(text: &str) -> u64 {
	let mut hash: u64 = 0xcbf29ce484222325;
	for byte in text.bytes() {
		hash ^= byte as u64;
		hash = hash.wrapping_mul(0x100000001b3);
	}
	hash
}

impl Session {
	pub fn new(ini: &Path) -> Result<Session> {
		let ini_path = std::fs::canonicalize(ini).with_context(|| format!("cannot find '{}'", ini.display()))?;
		// canonicalize gives a verbatim path on Windows; the plain form reads better and works the same
		let ini_path = match ini_path.to_str() {
			Some(text) if text.starts_with(r"\\?\") && !text.starts_with(r"\\?\UNC\") => PathBuf::from(&text[4..]),
			_ => ini_path,
		};
		let dir = ini_path.parent().map(Path::to_path_buf).context("the ini file has no parent directory")?;
		let mut key = ini_path.to_string_lossy().to_string();
		if cfg!(windows) {
			key = key.to_lowercase();
		}
		let id = format!("{:016x}", fnv1a64(&key));
		let runtime_dir = runtime_dir_for(&id)?;
		Ok(Session { ini_path, dir, id, endpoint: None, pid: None, runtime_dir })
	}

	/// A session from a registry record of a running dashboard: the file does not need to exist,
	/// and the endpoint and the process are the record's, whichever tool wrote it.
	pub fn from_record(record: &crate::registry::Record) -> Result<Session> {
		let ini_path = PathBuf::from(&record.ini_path);
		let dir = ini_path.parent().map(Path::to_path_buf).context("the ini file has no parent directory")?;
		let runtime_dir = runtime_dir_for(&record.id)?;
		Ok(Session { ini_path, dir, id: record.id.clone(), endpoint: Some(record.endpoint.clone()), pid: Some(record.pid), runtime_dir })
	}

	/// Makes the folder of the Unix sockets with mode 0700, or checks the one that is there: a folder
	/// of this user that nobody else can enter. Nothing to do on Windows.
	pub fn prepare_runtime_dir(&self) -> Result<()> {
		#[cfg(not(windows))]
		{
			check_private_dir(&self.runtime_dir, true)?;
		}
		Ok(())
	}

	/// Removes the Unix socket directory when the daemon exits. Nothing to do on Windows.
	pub fn cleanup_runtime_dir(&self) {
		#[cfg(not(windows))]
		{
			let _ = std::fs::remove_dir_all(&self.runtime_dir);
		}
	}

	/// Where the dashboard clients connect.
	pub fn control_endpoint(&self) -> String {
		if let Some(endpoint) = &self.endpoint {
			return endpoint.clone();
		}
		if cfg!(windows) {
			format!(r"\\.\pipe\servdash_cli.{}", self.id)
		} else {
			self.runtime_dir.join("dash.sock").to_string_lossy().to_string()
		}
	}

	/// Where the NeL service of a control section connects with `--ctrl`. The section name is
	/// reduced to characters that are safe in a pipe name, a socket path and a service command line.
	pub fn service_endpoint(&self, name: &str) -> String {
		let safe: String = name.chars().map(|c| if c.is_ascii_alphanumeric() || c == '_' || c == '-' || c == '.' { c } else { '_' }).collect();
		if cfg!(windows) {
			format!(r"\\.\pipe\servdash_cli.{}.{}", self.id, safe)
		} else {
			self.runtime_dir.join(format!("{}.sock", safe)).to_string_lossy().to_string()
		}
	}

	/// The daemon's own diagnostics, next to the ini file.
	pub fn log_path(&self) -> PathBuf {
		let stem = self.ini_path.file_stem().map(|s| s.to_string_lossy().to_string()).unwrap_or_else(|| "servdash".to_string());
		self.dir.join(format!("{}.servdash_cli.log", stem))
	}
}

#[cfg(all(test, not(windows)))]
mod tests {
	use super::check_private_dir;
	use std::os::unix::fs::PermissionsExt;

	/// A missing folder is made with mode 0700; one that others can enter, or a link, is refused.
	#[test]
	fn private_dir() {
		let dir = std::env::temp_dir().join(format!("servdash_cli.test.{}.private", std::process::id()));
		let link = std::env::temp_dir().join(format!("servdash_cli.test.{}.link", std::process::id()));
		let _ = std::fs::remove_dir_all(&dir);
		let _ = std::fs::remove_file(&link);
		assert!(!check_private_dir(&dir, false).expect("missing"));
		assert!(check_private_dir(&dir, true).expect("made"));
		assert_eq!(std::fs::metadata(&dir).expect("made").permissions().mode() & 0o777, 0o700);
		std::fs::set_permissions(&dir, std::fs::Permissions::from_mode(0o755)).expect("chmod");
		assert!(check_private_dir(&dir, false).is_err());
		std::fs::set_permissions(&dir, std::fs::Permissions::from_mode(0o700)).expect("chmod");
		assert!(check_private_dir(&dir, false).expect("private"));
		std::os::unix::fs::symlink(&dir, &link).expect("link");
		assert!(check_private_dir(&link, false).is_err());
		let _ = std::fs::remove_file(&link);
		let _ = std::fs::remove_dir_all(&dir);
	}
}
