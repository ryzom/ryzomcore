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

//! The lock that keeps a shard from being launched twice, shared with servdash_gui: a file next
//! to the ini, `<stem>.servdash.lock`, that the dashboard of the shard keeps locked while it runs,
//! with a lock of the system, so two dashboards cannot both hold it however they race, and the lock
//! goes with its process, a crashed one included. On Windows it is an exclusive LockFileEx of one
//! byte far past the content, the same byte in both tools, so the lines stay readable to others;
//! elsewhere it is an exclusive flock of the file. The holder writes three lines into the file, its
//! pid, its tool name and its host name, which only name it in messages. The file is never removed:
//! a dashboard that removed it could leave another one holding the lock of a file that has no name,
//! while a third one locks a new file under it.

use anyhow::Context;
use std::fmt;
use std::fs::{File, OpenOptions};
use std::io::{Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};
use std::time::Duration;

pub const TOOL_NAME: &str = "servdash_cli";

#[derive(Clone, Debug)]
pub struct Holder {
	pub pid: u32,
	pub tool: String,
	pub host: String,
}

impl fmt::Display for Holder {
	fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
		if self.pid == 0 {
			// it holds the lock and has not written its lines yet
			return write!(f, "a dashboard that has not written its name yet");
		}
		write!(f, "{} (pid {}) on {}", self.tool, self.pid, self.host)
	}
}

/// The lock of a shard, held until dropped.
pub struct ShardLock {
	file: File,
}

pub fn lock_path(ini: &Path) -> PathBuf {
	let stem = ini.file_stem().map(|s| s.to_string_lossy().to_string()).unwrap_or_else(|| "shard".to_string());
	ini.with_file_name(format!("{}.servdash.lock", stem))
}

#[cfg(windows)]
mod os {
	use std::fs::File;
	use std::io;
	use std::os::windows::io::AsRawHandle;
	use windows_sys::Win32::Foundation::{BOOL, HANDLE};

	const LOCKFILE_FAIL_IMMEDIATELY: u32 = 0x1;
	const LOCKFILE_EXCLUSIVE_LOCK: u32 = 0x2;
	const ERROR_LOCK_VIOLATION: i32 = 33;
	const COMPUTER_NAME_DNS_HOSTNAME: i32 = 1;
	/// The byte that is locked, 2^62, far past the lines: servdash_gui locks the same one.
	const LOCK_OFFSET_HIGH: u32 = 0x4000_0000;

	/// OVERLAPPED, of the IO feature of windows-sys, which this crate does not take.
	#[repr(C)]
	struct Overlapped {
		internal: usize,
		internal_high: usize,
		offset: u32,
		offset_high: u32,
		event: HANDLE,
	}

	#[link(name = "kernel32")]
	extern "system" {
		// of the FileSystem and SystemInformation features of windows-sys, which this crate does not take
		fn LockFileEx(file: HANDLE, flags: u32, reserved: u32, low: u32, high: u32, overlapped: *mut Overlapped) -> BOOL;
		fn GetComputerNameExW(name_type: i32, buffer: *mut u16, size: *mut u32) -> BOOL;
	}

	pub fn try_lock(file: &File, exclusive: bool) -> io::Result<bool> {
		let mut overlapped = Overlapped { internal: 0, internal_high: 0, offset: 0, offset_high: LOCK_OFFSET_HIGH, event: std::ptr::null_mut() };
		let flags = LOCKFILE_FAIL_IMMEDIATELY | if exclusive { LOCKFILE_EXCLUSIVE_LOCK } else { 0 };
		if unsafe { LockFileEx(file.as_raw_handle() as HANDLE, flags, 0, 1, 0, &mut overlapped) } != 0 {
			return Ok(true);
		}
		let e = io::Error::last_os_error();
		if e.raw_os_error() == Some(ERROR_LOCK_VIOLATION) {
			return Ok(false);
		}
		Err(e)
	}

	/// The DNS host name, as QSysInfo::machineHostName gives it to servdash_gui.
	pub fn host_name() -> Option<String> {
		let mut buffer = [0u16; 256];
		let mut size = buffer.len() as u32;
		if unsafe { GetComputerNameExW(COMPUTER_NAME_DNS_HOSTNAME, buffer.as_mut_ptr(), &mut size) } == 0 {
			return None;
		}
		Some(String::from_utf16_lossy(&buffer[..size as usize]))
	}
}

#[cfg(not(windows))]
mod os {
	use std::fs::File;
	use std::io;
	use std::os::fd::AsRawFd;

	pub fn try_lock(file: &File, exclusive: bool) -> io::Result<bool> {
		let operation = if exclusive { libc::LOCK_EX } else { libc::LOCK_SH } | libc::LOCK_NB;
		loop {
			if unsafe { libc::flock(file.as_raw_fd(), operation) } == 0 {
				return Ok(true);
			}
			let e = io::Error::last_os_error();
			match e.raw_os_error() {
				Some(libc::EWOULDBLOCK) => return Ok(false),
				Some(libc::EINTR) => continue,
				_ => return Err(e),
			}
		}
	}

	/// The host name, as QSysInfo::machineHostName gives it to servdash_gui.
	pub fn host_name() -> Option<String> {
		let mut buffer = [0u8; 256];
		if unsafe { libc::gethostname(buffer.as_mut_ptr() as *mut libc::c_char, buffer.len()) } != 0 {
			return None;
		}
		Some(String::from_utf8_lossy(&buffer[..buffer.iter().position(|&b| b == 0).unwrap_or(buffer.len())]).to_string())
	}
}

fn host_name() -> String {
	os::host_name().filter(|name| !name.is_empty()).unwrap_or_else(|| "an unknown host".to_string())
}

fn parse_holder(bytes: &[u8]) -> Option<Holder> {
	let text = std::str::from_utf8(bytes).ok()?;
	let mut lines = text.lines();
	let pid = lines.next()?.trim().parse().ok()?;
	let tool = lines.next().unwrap_or("").trim().to_string();
	let host = lines.next().unwrap_or("").trim().to_string();
	Some(Holder { pid, tool, host })
}

/// The lines of the dashboard that holds the lock, read again for a moment when it has not
/// written them yet (it locks the file, then writes them).
fn read_holder(path: &Path) -> Option<Holder> {
	for _ in 0..25 {
		if let Some(holder) = std::fs::read(path).ok().and_then(|bytes| parse_holder(&bytes)) {
			return Some(holder);
		}
		std::thread::sleep(Duration::from_millis(20));
	}
	None
}

fn describe_holder(path: &Path) -> String {
	match read_holder(path) {
		Some(holder) => holder.to_string(),
		None => format!("a dashboard that has not written its name into '{}' yet", path.display()),
	}
}

/// The dashboard holding the shard right now, if any: a look with a shared lock, which passes
/// when no dashboard holds the exclusive one. The lines of a dashboard that is gone are ignored.
pub fn holder(ini: &Path) -> Option<Holder> {
	let path = lock_path(ini);
	// no file: the shard was never opened here
	let file = OpenOptions::new().read(true).open(&path).ok()?;
	// the shared lock, when it passes, goes with the file
	// a file that cannot be locked at all says nothing here; ShardLock::acquire tells why
	match os::try_lock(&file, false) {
		Ok(false) => Some(read_holder(&path).unwrap_or(Holder { pid: 0, tool: String::new(), host: String::new() })),
		Ok(true) | Err(_) => None,
	}
}

impl ShardLock {
	/// Takes the lock for this process; the error names the dashboard that holds it, or why the
	/// lock cannot be taken.
	pub fn acquire(ini: &Path) -> anyhow::Result<ShardLock> {
		let path = lock_path(ini);
		let mut options = OpenOptions::new();
		options.read(true).write(true).create(true).truncate(false);
		// made readable by this user only: another account that could open it could hold the lock shared,
		// and no dashboard could then take the shard
		#[cfg(unix)]
		std::os::unix::fs::OpenOptionsExt::mode(&mut options, 0o600);
		let mut file = options.open(&path).with_context(|| format!("cannot open the lock '{}' of the shard", path.display()))?;
		// a look of another tool (holder) holds the byte shared for a moment: tried again a few times
		for _ in 0..5 {
			let locked = os::try_lock(&file, true).with_context(|| {
				format!(
					"cannot lock '{}': the dashboard holds a file lock there while it runs, so the folder of the shard's ini file must be on a file system that supports file locks (a local disk does; some network and FUSE mounts do not)",
					path.display()
				)
			})?;
			if locked {
				let lines = format!("{}\n{}\n{}\n", std::process::id(), TOOL_NAME, host_name());
				file.set_len(0)
					.and_then(|()| file.seek(SeekFrom::Start(0)))
					.and_then(|_| file.write_all(lines.as_bytes()))
					.and_then(|()| file.flush())
					.with_context(|| format!("cannot write '{}'", path.display()))?;
				return Ok(ShardLock { file });
			}
			std::thread::sleep(Duration::from_millis(10));
		}
		anyhow::bail!("'{}' is already open in {}", ini.display(), describe_holder(&path))
	}
}

impl Drop for ShardLock {
	fn drop(&mut self) {
		// the lines go while the lock is still held; the lock goes when the file closes, the file stays
		let _ = self.file.set_len(0);
	}
}

#[cfg(test)]
mod tests {
	use super::*;

	/// Of several takers at once exactly one holds the lock, and it names its holder to the others;
	/// it goes with its holder, leftover lines and all, and the file stays where it is.
	#[test]
	fn lock_is_taken_once() {
		let dir = std::env::temp_dir().join(format!("servdash_cli.test.{}.lock", std::process::id()));
		let _ = std::fs::remove_dir_all(&dir);
		std::fs::create_dir_all(&dir).expect("folder");
		let ini = dir.join("shard.ini");
		let path = lock_path(&ini);
		// the lines of a dashboard that is gone hold nothing
		std::fs::write(&path, format!("{}\n{}\n{}\n", 0x7fff_fff0u32, TOOL_NAME, host_name())).expect("leftover");
		assert!(holder(&ini).is_none());
		let barrier = std::sync::Arc::new(std::sync::Barrier::new(8));
		let threads: Vec<_> = (0..8)
			.map(|_| {
				let ini = ini.clone();
				let barrier = barrier.clone();
				std::thread::spawn(move || {
					barrier.wait();
					ShardLock::acquire(&ini).map_err(|e| e.to_string())
				})
			})
			.collect();
		let takers: Vec<_> = threads.into_iter().map(|taker| taker.join().expect("taker")).collect();
		let held: Vec<&ShardLock> = takers.iter().filter_map(|taken| taken.as_ref().ok()).collect();
		assert_eq!(held.len(), 1, "{:?}", takers.iter().map(|taken| taken.as_ref().err()).collect::<Vec<_>>());
		for refused in takers.iter().filter_map(|taken| taken.as_ref().err()) {
			assert!(refused.contains(&format!("(pid {})", std::process::id())), "{}", refused);
		}
		assert_eq!(holder(&ini).map(|h| h.pid), Some(std::process::id()));
		drop(takers);
		assert!(holder(&ini).is_none());
		assert!(path.exists());
		let again = ShardLock::acquire(&ini).expect("again");
		drop(again);
		let _ = std::fs::remove_dir_all(&dir);
	}
}
