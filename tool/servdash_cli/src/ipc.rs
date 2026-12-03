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

//! Local byte streams: named pipes on Windows, Unix domain sockets elsewhere. The daemon
//! listens on them for its clients and for the NeL services of the control sections.
//!
//! Only the current user gets through, either way, as with CLocalPipe of NeL. Windows: a pipe
//! of the daemon holds an access list of the current user only (the default one lets everyone
//! read, anonymous included) and the integrity level of an elevated daemon, and rejects remote
//! clients; a client refuses a pipe that another account made first under the name. Elsewhere:
//! the sockets live in a folder of this user with mode 0700 (session.rs), and both sides refuse
//! a peer of another user.

use std::io;
use tokio::io::{AsyncRead, AsyncWrite};

pub trait AsyncRw: AsyncRead + AsyncWrite + Send + Unpin {}
impl<T: AsyncRead + AsyncWrite + Send + Unpin> AsyncRw for T {}

pub type Stream = Box<dyn AsyncRw>;

/// A listener that is not of this user: it would get what the client sends, and answer as the dashboard.
fn refused(endpoint: &str, reason: impl std::fmt::Display) -> io::Error {
	io::Error::new(
		io::ErrorKind::PermissionDenied,
		format!(
			"'{}' is refused: {}. Only a dashboard of this user may serve it; another account may have taken the name first: stop the process that serves it, then start the dashboard again",
			endpoint, reason
		),
	)
}

#[cfg(windows)]
mod imp {
	use super::{refused, Stream};
	use std::ffi::c_void;
	use std::io;
	use std::mem::size_of;
	use std::os::windows::io::AsRawHandle;
	use std::ptr::null_mut;
	use std::time::Duration;
	use tokio::net::windows::named_pipe::{ClientOptions, NamedPipeClient, NamedPipeServer, ServerOptions};
	use windows_sys::Win32::Foundation::{CloseHandle, LocalFree, BOOL, GENERIC_ALL, HANDLE};
	use windows_sys::Win32::Security::{
		AddAccessAllowedAce, AddMandatoryAce, EqualSid, GetKernelObjectSecurity, GetLengthSid, GetSecurityDescriptorOwner, GetSidSubAuthority,
		GetSidSubAuthorityCount, GetTokenInformation, InitializeAcl, InitializeSecurityDescriptor, SetSecurityDescriptorDacl, SetSecurityDescriptorSacl,
		TokenIntegrityLevel, TokenOwner, TokenUser, ACCESS_ALLOWED_ACE, ACL, ACL_REVISION, OWNER_SECURITY_INFORMATION, PSECURITY_DESCRIPTOR, PSID,
		SECURITY_ATTRIBUTES, SECURITY_DESCRIPTOR, TOKEN_INFORMATION_CLASS, TOKEN_QUERY,
	};
	use windows_sys::Win32::System::Threading::{GetCurrentProcess, OpenProcessToken};

	const ERROR_FILE_NOT_FOUND: i32 = 2;
	const ERROR_ACCESS_DENIED: i32 = 5;
	const ERROR_PIPE_BUSY: i32 = 231;
	// SecurityIdentification << 16, for CreateFile; std adds SECURITY_SQOS_PRESENT itself
	const SECURITY_IDENTIFICATION: u32 = 0x0001_0000;
	/// How long a client waits for a free instance of a pipe.
	const BUSY_WAIT: Duration = Duration::from_secs(5);
	// of the SystemServices feature of windows-sys, which this crate does not take
	const SECURITY_DESCRIPTOR_REVISION: u32 = 1;
	const SECURITY_MANDATORY_HIGH_RID: u32 = 0x3000;
	const SYSTEM_MANDATORY_LABEL_NO_WRITE_UP: u32 = 0x1;
	const SYSTEM_MANDATORY_LABEL_NO_READ_UP: u32 = 0x2;

	#[link(name = "kernel32")]
	extern "system" {
		// of the Pipes feature of windows-sys, which this crate does not take
		fn GetNamedPipeServerProcessId(pipe: HANDLE, server_process_id: *mut u32) -> BOOL;
	}

	#[link(name = "advapi32")]
	extern "system" {
		// of the Security_Authorization feature of windows-sys, which this crate does not take
		fn ConvertSidToStringSidW(sid: PSID, string_sid: *mut *mut u16) -> BOOL;
	}

	/// A SID as text (S-1-5-21-...), for a message.
	fn sid_text(sid: PSID) -> String {
		let mut text: *mut u16 = null_mut();
		if unsafe { ConvertSidToStringSidW(sid, &mut text) } == 0 || text.is_null() {
			return "a SID that cannot be shown".to_string();
		}
		let length = (0..).take_while(|&i| unsafe { *text.add(i) } != 0).count();
		let result = String::from_utf16_lossy(unsafe { std::slice::from_raw_parts(text, length) });
		unsafe { LocalFree(text as _) };
		result
	}

	fn annotate(e: io::Error, what: &str) -> io::Error {
		io::Error::new(e.kind(), format!("{}: {}", what, e))
	}

	/// A SID, copied into a buffer aligned for it.
	struct Sid(Vec<u32>);

	impl Sid {
		/// # Safety
		/// sid points at a valid SID.
		unsafe fn copy(sid: PSID) -> Sid {
			let size = GetLengthSid(sid) as usize;
			let mut buffer = vec![0u32; size.div_ceil(4)];
			std::ptr::copy_nonoverlapping(sid as *const u8, buffer.as_mut_ptr() as *mut u8, size);
			Sid(buffer)
		}

		fn ptr(&self) -> PSID {
			self.0.as_ptr() as PSID
		}

		fn size(&self) -> usize {
			unsafe { GetLengthSid(self.ptr()) as usize }
		}
	}

	/// The token of this process, closed when dropped.
	struct Token(HANDLE);

	impl Token {
		fn current() -> io::Result<Token> {
			let mut handle: HANDLE = null_mut();
			if unsafe { OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &mut handle) } == 0 {
				return Err(annotate(io::Error::last_os_error(), "cannot read the process token"));
			}
			Ok(Token(handle))
		}

		/// The SID the token gives for TokenUser (its user), TokenOwner (the default owner of what the process makes) or
		/// TokenIntegrityLevel (the label of its integrity level): each of those structures begins with it.
		fn sid(&self, class: TOKEN_INFORMATION_CLASS, what: &str) -> io::Result<Sid> {
			let mut length = 0u32;
			unsafe { GetTokenInformation(self.0, class, null_mut(), 0, &mut length) };
			// aligned for the structure, which holds a pointer
			let mut buffer = vec![0u64; (length as usize).div_ceil(8).max(1)];
			if length == 0 || unsafe { GetTokenInformation(self.0, class, buffer.as_mut_ptr() as *mut c_void, length, &mut length) } == 0 {
				return Err(annotate(io::Error::last_os_error(), &format!("cannot read the {} of the process", what)));
			}
			Ok(unsafe { Sid::copy(*(buffer.as_ptr() as *const PSID)) })
		}
	}

	impl Drop for Token {
		fn drop(&mut self) {
			unsafe { CloseHandle(self.0) };
		}
	}

	/// An access control list with one entry for a SID, which add makes: an access allowed entry, or a mandatory label,
	/// which is laid out as one. In a buffer aligned for it.
	fn single_entry_acl(sid: &Sid, add: impl FnOnce(*mut ACL, PSID) -> BOOL) -> io::Result<Vec<u32>> {
		// the header, then the entry, whose SidStart field the SID overlaps
		let size = size_of::<ACL>() + size_of::<ACCESS_ALLOWED_ACE>() - size_of::<u32>() + sid.size();
		let mut buffer = vec![0u32; size.div_ceil(4)];
		let acl = buffer.as_mut_ptr() as *mut ACL;
		if unsafe { InitializeAcl(acl, size as u32, ACL_REVISION) } == 0 || add(acl, sid.ptr()) == 0 {
			return Err(io::Error::last_os_error());
		}
		Ok(buffer)
	}

	/// The security of the pipes of this process, as CLocalPipeListener of NeL makes it: an access list that holds the
	/// current user only, and for an elevated process the label of its integrity level, with no write up and no read
	/// up, so a process of the user that is not elevated can neither send nor read.
	struct PipeSecurity {
		user: Sid,
		label: Option<Sid>,
	}

	impl PipeSecurity {
		fn current() -> io::Result<PipeSecurity> {
			let token = Token::current()?;
			let user = token.sid(TokenUser, "user")?;
			let level = token.sid(TokenIntegrityLevel, "integrity level")?;
			let count = unsafe { *GetSidSubAuthorityCount(level.ptr()) };
			if count == 0 {
				return Err(io::Error::other("the integrity level of the process has no level in it"));
			}
			let rid = unsafe { *GetSidSubAuthority(level.ptr(), count as u32 - 1) };
			Ok(PipeSecurity { user, label: (rid >= SECURITY_MANDATORY_HIGH_RID).then_some(level) })
		}

		/// An instance of the pipe, with this security.
		fn create(&self, options: &ServerOptions, name: &str) -> io::Result<NamedPipeServer> {
			let dacl = single_entry_acl(&self.user, |acl, sid| unsafe { AddAccessAllowedAce(acl, ACL_REVISION, GENERIC_ALL, sid) })
				.map_err(|e| annotate(e, "cannot build the access list of the pipe"))?;
			let sacl = match &self.label {
				Some(label) => Some(
					single_entry_acl(label, |acl, sid| unsafe {
						AddMandatoryAce(acl, ACL_REVISION, 0, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP | SYSTEM_MANDATORY_LABEL_NO_READ_UP, sid)
					})
					.map_err(|e| annotate(e, "cannot give the pipe the integrity level of this elevated process"))?,
				),
				None => None,
			};
			let mut descriptor: SECURITY_DESCRIPTOR = unsafe { std::mem::zeroed() };
			let descriptor_ptr = &mut descriptor as *mut SECURITY_DESCRIPTOR as PSECURITY_DESCRIPTOR;
			let built = unsafe {
				InitializeSecurityDescriptor(descriptor_ptr, SECURITY_DESCRIPTOR_REVISION) != 0
					&& SetSecurityDescriptorDacl(descriptor_ptr, 1, dacl.as_ptr() as *const ACL, 0) != 0
					&& sacl.as_ref().is_none_or(|sacl| SetSecurityDescriptorSacl(descriptor_ptr, 1, sacl.as_ptr() as *const ACL, 0) != 0)
			};
			if !built {
				return Err(annotate(io::Error::last_os_error(), "cannot build the security descriptor of the pipe"));
			}
			let mut attributes =
				SECURITY_ATTRIBUTES { nLength: size_of::<SECURITY_ATTRIBUTES>() as u32, lpSecurityDescriptor: descriptor_ptr, bInheritHandle: 0 };
			// the descriptor and the lists it points to outlive the call
			unsafe { options.create_with_security_attributes_raw(name, &mut attributes as *mut SECURITY_ATTRIBUTES as *mut c_void) }
		}
	}

	/// The pipe must belong to the user of this process, or to the default owner of what this process makes (the
	/// Administrators of an elevated process). Its owner is the one of its first instance, so a pipe that another account
	/// made first under the name does not pass, as with CLocalPipe::checkPeerUser of NeL.
	fn check_owner(handle: HANDLE) -> io::Result<()> {
		let mut length = 0u32;
		unsafe { GetKernelObjectSecurity(handle, OWNER_SECURITY_INFORMATION, null_mut(), 0, &mut length) };
		let mut buffer = vec![0u64; (length as usize).div_ceil(8).max(1)];
		let descriptor = buffer.as_mut_ptr() as PSECURITY_DESCRIPTOR;
		let mut owner: PSID = null_mut();
		let mut defaulted: BOOL = 0;
		if length == 0
			|| unsafe { GetKernelObjectSecurity(handle, OWNER_SECURITY_INFORMATION, descriptor, length, &mut length) } == 0
			|| unsafe { GetSecurityDescriptorOwner(descriptor, &mut owner, &mut defaulted) } == 0
		{
			return Err(annotate(io::Error::last_os_error(), "cannot read the owner of the pipe"));
		}
		if owner.is_null() {
			return Err(io::Error::other("the pipe has no owner"));
		}
		let token = Token::current()?;
		let user = token.sid(TokenUser, "user")?;
		let default_owner = token.sid(TokenOwner, "default owner")?;
		if unsafe { EqualSid(owner, user.ptr()) != 0 || EqualSid(owner, default_owner.ptr()) != 0 } {
			return Ok(());
		}
		Err(io::Error::other(format!("the pipe belongs to another user ({}), not to this one ({})", sid_text(owner), sid_text(user.ptr()))))
	}

	pub struct Listener {
		name: String,
		security: PipeSecurity,
		/// The instance that waits for the next client. The listener holds one at all times, so the
		/// name never goes, and no other process can make the pipe anew under it.
		next: NamedPipeServer,
	}

	impl Listener {
		/// Fails with AddrInUse when the pipe exists already, whoever made it.
		pub fn bind(name: &str) -> io::Result<Listener> {
			let security = PipeSecurity::current()?;
			let next = security.create(ServerOptions::new().first_pipe_instance(true).reject_remote_clients(true), name).map_err(|e| {
				if e.raw_os_error() == Some(ERROR_ACCESS_DENIED) || e.raw_os_error() == Some(ERROR_PIPE_BUSY) {
					io::Error::new(io::ErrorKind::AddrInUse, e)
				} else {
					e
				}
			})?;
			Ok(Listener { name: name.to_string(), security, next })
		}

		pub async fn accept(&mut self) -> io::Result<Stream> {
			if let Err(e) = self.next.connect().await {
				// a client that came and went, or an instance that failed: a fresh instance waits for the next
				// client, made before the failed one goes, so the name is never let go
				if let Ok(fresh) = self.security.create(ServerOptions::new().reject_remote_clients(true), &self.name) {
					self.next = fresh;
				}
				return Err(e);
			}
			// the client gets this instance once another one waits for the next client, as CLocalPipeListener of NeL
			// hands them out: a client arriving in between finds a listener, and the name is never let go
			let mut warned = false;
			loop {
				match self.security.create(ServerOptions::new().reject_remote_clients(true), &self.name) {
					Ok(next) => return Ok(Box::new(std::mem::replace(&mut self.next, next))),
					Err(e) => {
						if !std::mem::replace(&mut warned, true) {
							crate::log::note(&format!(
								"cannot make another instance of the pipe '{}': {}; the client that connected waits until one can be made",
								self.name, e
							));
						}
						tokio::time::sleep(Duration::from_millis(200)).await;
					}
				}
			}
		}
	}

	async fn open(name: &str) -> io::Result<NamedPipeClient> {
		// every instance busy: the dashboard has not made the next one yet, or it is closing and its clients
		// still hold the last ones; it gets this long to make one, or to be gone
		let busy_until = std::time::Instant::now() + BUSY_WAIT;
		let mut missing = 0;
		loop {
			// identification only (the default of ClientOptions): the process behind the name cannot act as this user
			let client = match ClientOptions::new().open(name) {
				Ok(client) => client,
				Err(e) if e.raw_os_error() == Some(ERROR_PIPE_BUSY) => {
					if std::time::Instant::now() >= busy_until {
						return Err(io::Error::new(
							io::ErrorKind::TimedOut,
							format!(
								"'{}' has no free instance after {} s: the dashboard takes no new connection (it may be closing, or hung); try again in a moment",
								name,
								BUSY_WAIT.as_secs()
							),
						));
					}
					tokio::time::sleep(Duration::from_millis(20)).await;
					continue;
				}
				// a QLocalServer (servdash_gui) has no listening instance between accepting a client
				// and creating the next one in its event loop; a short retry bridges that gap
				Err(e) if e.raw_os_error() == Some(ERROR_FILE_NOT_FOUND) && missing < 5 => {
					missing += 1;
					tokio::time::sleep(Duration::from_millis(20)).await;
					continue;
				}
				// the access list, or the integrity level, of the pipe keeps this process out
				Err(e) if e.raw_os_error() == Some(ERROR_ACCESS_DENIED) => {
					return Err(io::Error::new(
						io::ErrorKind::PermissionDenied,
						format!(
							"'{}' cannot be opened: access is denied. Either the dashboard runs elevated, and only an elevated process reaches it: run this from an elevated shell; or another account made the pipe: stop the process that serves it, then start the dashboard again",
							name
						),
					));
				}
				Err(e) => return Err(e),
			};
			check_owner(client.as_raw_handle() as HANDLE).map_err(|e| refused(name, e))?;
			return Ok(client);
		}
	}

	pub async fn connect(name: &str) -> io::Result<Stream> {
		Ok(Box::new(open(name).await?))
	}

	pub async fn connect_peer(name: &str) -> io::Result<(Stream, u32)> {
		let client = open(name).await?;
		let mut pid = 0u32;
		if unsafe { GetNamedPipeServerProcessId(client.as_raw_handle() as HANDLE, &mut pid) } == 0 {
			return Err(annotate(io::Error::last_os_error(), &format!("cannot tell which process serves '{}'", name)));
		}
		let stream: Stream = Box::new(client);
		Ok((stream, pid))
	}

	pub fn serving_process(name: &str) -> Option<u32> {
		use std::os::windows::fs::OpenOptionsExt;
		// identification only: the process behind the name, which may be another account's, cannot act as this user
		let pipe = std::fs::OpenOptions::new().read(true).write(true).security_qos_flags(SECURITY_IDENTIFICATION).open(name).ok()?;
		let mut pid = 0u32;
		(unsafe { GetNamedPipeServerProcessId(pipe.as_raw_handle() as HANDLE, &mut pid) } != 0).then_some(pid)
	}
}

#[cfg(not(windows))]
mod imp {
	use super::{refused, Stream};
	use std::io;
	use std::os::unix::fs::PermissionsExt;
	use std::path::Path;
	use tokio::net::{UnixListener, UnixStream};

	/// Why the process at the other end is refused, or None when it runs as the current user; one whose user cannot be
	/// read is refused.
	fn peer_refusal(stream: &UnixStream) -> Option<String> {
		match stream.peer_cred() {
			Ok(cred) if cred.uid() == unsafe { libc::geteuid() } => None,
			Ok(cred) => Some(format!("it runs as the user {}, not as this one", cred.uid())),
			Err(e) => Some(format!("its user cannot be read: {}", e)),
		}
	}

	pub struct Listener {
		listener: UnixListener,
		path: String,
	}

	impl Listener {
		/// Fails with AddrInUse when another process already serves this path. A socket file
		/// nobody listens on is a leftover of a crashed daemon and is replaced.
		pub fn bind(path: &str) -> io::Result<Listener> {
			let p = Path::new(path);
			if p.exists() {
				match std::os::unix::net::UnixStream::connect(p) {
					Ok(_) => return Err(io::Error::new(io::ErrorKind::AddrInUse, "a daemon is already listening")),
					Err(_) => {
						std::fs::remove_file(p)?;
					}
				}
			}
			let listener = UnixListener::bind(p)?;
			// mode 0600 in a folder of mode 0700, as CLocalPipeListener of NeL makes it
			std::fs::set_permissions(p, std::fs::Permissions::from_mode(0o600))?;
			Ok(Listener { listener, path: path.to_string() })
		}

		pub async fn accept(&mut self) -> io::Result<Stream> {
			loop {
				let (stream, _) = self.listener.accept().await?;
				// the modes of the socket and its folder keep other users out already; this is the second lock
				match peer_refusal(&stream) {
					None => return Ok(Box::new(stream)),
					Some(reason) => crate::log::note(&format!("refused a connection on '{}': {}", self.path, reason)),
				}
			}
		}
	}

	async fn open(path: &str) -> io::Result<UnixStream> {
		let stream = UnixStream::connect(path).await?;
		match peer_refusal(&stream) {
			None => Ok(stream),
			Some(reason) => Err(refused(path, reason)),
		}
	}

	pub async fn connect(path: &str) -> io::Result<Stream> {
		Ok(Box::new(open(path).await?))
	}

	pub async fn connect_peer(path: &str) -> io::Result<(Stream, u32)> {
		let stream = open(path).await?;
		let pid =
			stream.peer_cred().ok().and_then(|cred| cred.pid()).ok_or_else(|| io::Error::other(format!("cannot tell which process listens on '{}'", path)))?;
		let stream: Stream = Box::new(stream);
		Ok((stream, pid as u32))
	}

	pub fn serving_process(path: &str) -> Option<u32> {
		use std::os::fd::AsRawFd;
		let stream = std::os::unix::net::UnixStream::connect(path).ok()?;
		peer_pid(stream.as_raw_fd())
	}

	#[cfg(target_os = "linux")]
	fn peer_pid(fd: libc::c_int) -> Option<u32> {
		let mut cred = libc::ucred { pid: 0, uid: 0, gid: 0 };
		let mut length = std::mem::size_of::<libc::ucred>() as libc::socklen_t;
		let read = unsafe { libc::getsockopt(fd, libc::SOL_SOCKET, libc::SO_PEERCRED, &mut cred as *mut libc::ucred as *mut libc::c_void, &mut length) };
		(read == 0).then_some(cred.pid as u32)
	}

	#[cfg(target_os = "macos")]
	fn peer_pid(fd: libc::c_int) -> Option<u32> {
		let mut pid: libc::pid_t = 0;
		let mut length = std::mem::size_of::<libc::pid_t>() as libc::socklen_t;
		let read = unsafe { libc::getsockopt(fd, libc::SOL_LOCAL, libc::LOCAL_PEERPID, &mut pid as *mut libc::pid_t as *mut libc::c_void, &mut length) };
		(read == 0).then_some(pid as u32)
	}

	#[cfg(not(any(target_os = "linux", target_os = "macos")))]
	fn peer_pid(_fd: libc::c_int) -> Option<u32> {
		None
	}
}

/// Connects to a listener of this user; one of another user is refused with PermissionDenied.
pub use imp::connect;
/// Connects as connect does, and gives the process that listens, as the system tells it: a caller checks it reached
/// the dashboard it meant.
pub use imp::connect_peer;
/// The process that serves the endpoint, whoever it is, when the system tells it to this process: for the message
/// about an endpoint that another process holds. Blocks for as long as a local connect takes.
pub use imp::serving_process;
pub use imp::Listener;

/// Whether anything listens at the endpoint right now, whoever it is: a listener that connect refuses counts. For a
/// wait until the endpoint is gone; a caller that needs the dashboard connects and looks at the error.
pub async fn is_listening(endpoint: &str) -> bool {
	match connect(endpoint).await {
		Ok(_) => true,
		Err(e) => !is_absent(&e),
	}
}

pub fn is_in_use(err: &io::Error) -> bool {
	err.kind() == io::ErrorKind::AddrInUse
}

/// Whether a connect failed because nothing listens at the endpoint, rather than on a listener it refused or could
/// not reach.
pub fn is_absent(err: &io::Error) -> bool {
	matches!(err.kind(), io::ErrorKind::NotFound | io::ErrorKind::ConnectionRefused)
}

#[cfg(test)]
mod tests {
	use super::*;

	fn endpoint(tag: &str) -> String {
		if cfg!(windows) {
			format!(r"\\.\pipe\servdash_cli.test.{}.{}", std::process::id(), tag)
		} else {
			std::env::temp_dir().join(format!("servdash_cli.test.{}.{}.sock", std::process::id(), tag)).to_string_lossy().to_string()
		}
	}

	fn remove(endpoint: &str) {
		if !cfg!(windows) {
			let _ = std::fs::remove_file(endpoint);
		}
	}

	/// A listener of this process passes the checks of its clients, which find that this process serves it.
	#[tokio::test]
	async fn own_listener_passes() {
		let name = endpoint("own");
		let mut listener = Listener::bind(&name).expect("bind");
		let accepted = tokio::spawn(async move {
			listener.accept().await?;
			listener.accept().await.map(|_| ())
		});
		let (_, pid) = connect_peer(&name).await.expect("connect");
		assert_eq!(pid, std::process::id());
		assert!(is_listening(&name).await);
		accepted.await.expect("join").expect("accept");
		remove(&name);
	}

	/// The first listener holds the name; a second one cannot join it.
	#[tokio::test]
	async fn second_listener_is_refused() {
		let name = endpoint("twice");
		let _first = Listener::bind(&name).expect("bind");
		let second = Listener::bind(&name);
		assert!(second.as_ref().is_err_and(is_in_use), "{:?}", second.err());
		remove(&name);
	}

	/// Nothing listening is told apart from a listener that is refused.
	#[tokio::test]
	async fn nothing_listens() {
		let error = connect(&endpoint("none")).await.err().expect("nothing listens");
		assert!(is_absent(&error), "{:?}", error);
	}
}
