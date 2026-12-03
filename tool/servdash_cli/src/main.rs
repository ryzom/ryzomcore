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

//! servdash_cli: the service dashboard of the quick start package as a terminal tool, for
//! Windows and Linux, with the daemon and client split of tmux so a shard keeps running
//! when the terminal goes away.

mod ansi;
mod client;
mod config;
mod daemon;
mod ipc;
mod launch_ctrl;
mod log;
mod mcp;
mod proto;
mod registry;
mod session;
mod shard_lock;
mod spawn;
mod ui;

use anyhow::{bail, Context, Result};
use session::Session;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

const USAGE: &str = "servdash_cli, service dashboard for Ryzom Core

Usage:
  servdash_cli [options] <dashboard.ini | running dashboard>
  servdash_cli --list
  servdash_cli --shutdown-all
  servdash_cli --mcp [<dashboard.ini>...]

Starts the dashboard daemon for the ini file when none runs, then attaches
to it. Detaching (F10) or closing the terminal leaves the services running.
A running dashboard can be given instead of the ini file, from any directory:
its number in --list, its title, its id or a prefix of it, or the ini path.

Options:
  -l, --list       list the running dashboards of this user
  -d, --detach     start the daemon without attaching
  -a, --attach     attach only, fail when no daemon runs
      --shutdown   stop all services and exit the daemon
      --shutdown-all  stop every running dashboard of this user, with its services
      --status     print the state of every process and exit
      --endpoint   print the local endpoint of the daemon and exit
      --mcp        serve the Model Context Protocol on stdin and stdout, for an
                   agent: every running dashboard of this user, as it comes and
                   goes; the ini files given are started first. Logs, state,
                   commands and start/stop orders. The dashboards outlive it.
  -h, --help       this text
  -V, --version    the version

Keys:
  F5 start/stop  F6 kill  F7 start all  F8 stop all  F2 compact log prefixes
  F3 wrap long lines  F4 timestamps  F10 detach  F12 twice: stop all and quit  Alt+Up/Down or Ctrl+Up/Down select
  Tab complete the command, Shift+Tab the next completion  Alt+1..9 press a console button
  PgUp/PgDn scroll  Enter send the input line
";

struct Options {
	ini: Option<PathBuf>,
	/// Every dashboard given, for --mcp.
	inis: Vec<PathBuf>,
	mcp: bool,
	daemon: bool,
	detach: bool,
	attach: bool,
	shutdown: bool,
	shutdown_all: bool,
	status: bool,
	endpoint: bool,
	list: bool,
}

fn parse_args() -> Result<Options> {
	let mut options = Options {
		ini: None,
		inis: Vec::new(),
		mcp: false,
		daemon: false,
		detach: false,
		attach: false,
		shutdown: false,
		shutdown_all: false,
		status: false,
		endpoint: false,
		list: false,
	};
	for arg in std::env::args().skip(1) {
		match arg.as_str() {
			"-h" | "--help" => {
				print!("{}", USAGE);
				std::process::exit(0);
			}
			"-V" | "--version" => {
				println!("servdash_cli {}", env!("CARGO_PKG_VERSION"));
				std::process::exit(0);
			}
			"--daemon" => options.daemon = true,
			"-d" | "--detach" => options.detach = true,
			"-a" | "--attach" => options.attach = true,
			"--shutdown" => options.shutdown = true,
			"--shutdown-all" => options.shutdown_all = true,
			"--status" => options.status = true,
			"--endpoint" => options.endpoint = true,
			"-l" | "--list" => options.list = true,
			"--mcp" => options.mcp = true,
			other if other.starts_with('-') => bail!("unknown option '{}'\n\n{}", other, USAGE),
			other => {
				if options.ini.is_none() {
					options.ini = Some(PathBuf::from(other));
				}
				options.inis.push(PathBuf::from(other));
			}
		}
	}
	if options.inis.len() > 1 && !options.mcp {
		bail!("only one dashboard can be given\n\n{}", USAGE);
	}
	if options.ini.is_none() && !options.list && !options.shutdown_all && !options.mcp {
		bail!("{}", USAGE);
	}
	Ok(options)
}

/// The dashboard the command line names: an ini file, or a running dashboard by number,
/// title, id or path. Starting a daemon needs the file itself.
async fn resolve_session(target: &Path, options: &Options) -> Result<Session> {
	if target.is_file() {
		return Session::new(target);
	}
	let selector = target.to_string_lossy();
	match registry::resolve(&selector).await {
		Ok(record) => Session::from_record(&record),
		Err(e) => {
			if options.daemon || options.endpoint {
				bail!("cannot find '{}'", selector);
			}
			bail!("'{}' is not an ini file and {}", selector, e)
		}
	}
}

async fn run_daemon(session: Session) -> Result<()> {
	log::set_file(session.log_path());
	if let Err(e) = daemon::run(session).await {
		log::note(&format!("daemon failed: {:#}", e));
		return Err(e);
	}
	Ok(())
}

async fn shutdown(session: &Session) -> Result<()> {
	let endpoint = session.control_endpoint();
	let Some(stream) = connect_dashboard(session).await? else {
		println!("No dashboard daemon runs for '{}'.", session.ini_path.display());
		return Ok(());
	};
	let (reader, mut writer) = tokio::io::split(stream);
	proto::write_msg(&mut writer, &proto::ClientMsg::Hello { version: proto::VERSION }).await?;
	proto::write_msg(&mut writer, &proto::ClientMsg::Shutdown).await?;
	println!("Stopping all services...");
	use tokio::io::AsyncBufReadExt;
	let mut lines = tokio::io::BufReader::new(reader).lines();
	let wait = async {
		while let Ok(Some(line)) = lines.next_line().await {
			if let Ok(proto::DaemonMsg::Bye) = proto::parse_msg::<proto::DaemonMsg>(&line) {
				break;
			}
		}
	};
	match tokio::time::timeout(Duration::from_secs(120), wait).await {
		Ok(()) => {
			// the daemon closes its endpoint and leaves the registry right after the Bye
			let gone = Instant::now() + Duration::from_secs(3);
			while Instant::now() < gone && ipc::is_listening(&endpoint).await {
				tokio::time::sleep(Duration::from_millis(50)).await;
			}
			println!("The dashboard daemon exited.");
		}
		Err(_) => println!("The services are still stopping; the daemon exits when they are gone."),
	}
	Ok(())
}

/// Stops every running dashboard of this user, all at once.
async fn shutdown_all() -> Result<()> {
	let records = registry::running().await?;
	if records.is_empty() {
		println!("No dashboard is running.");
		return Ok(());
	}
	let mut tasks = tokio::task::JoinSet::new();
	for record in records {
		tasks.spawn(async move {
			println!("Stopping '{}' ({})...", record.title, record.ini_path);
			let session = Session::from_record(&record)?;
			shutdown(&session).await
		});
	}
	let mut failed = false;
	while let Some(result) = tasks.join_next().await {
		match result {
			Ok(Ok(())) => {}
			Ok(Err(e)) => {
				eprintln!("{:#}", e);
				failed = true;
			}
			Err(e) => {
				eprintln!("{}", e);
				failed = true;
			}
		}
	}
	if failed {
		bail!("not every dashboard could be stopped");
	}
	Ok(())
}

async fn status(session: &Session) -> Result<()> {
	let Some(stream) = connect_dashboard(session).await? else {
		println!("No dashboard daemon runs for '{}'.", session.ini_path.display());
		return Ok(());
	};
	let (reader, mut writer) = tokio::io::split(stream);
	proto::write_msg(&mut writer, &proto::ClientMsg::Hello { version: proto::VERSION }).await?;
	use tokio::io::AsyncBufReadExt;
	let mut lines = tokio::io::BufReader::new(reader).lines();
	let wait = async {
		while let Ok(Some(line)) = lines.next_line().await {
			match proto::parse_msg::<proto::DaemonMsg>(&line) {
				Ok(proto::DaemonMsg::Hello { title, .. }) => println!("{}", title),
				Ok(proto::DaemonMsg::Processes { processes }) => {
					for p in processes {
						println!("{:<24} {:<9} {}", p.name, format!("{:?}", p.state), p.title);
					}
					break;
				}
				_ => {}
			}
		}
	};
	if tokio::time::timeout(Duration::from_secs(10), wait).await.is_err() {
		bail!("the dashboard daemon did not answer");
	}
	Ok(())
}

/// A connection to the dashboard of the session, None when nothing listens on its endpoint.
/// Whoever listens there must be that dashboard, as nel_mcp checks its endpoints: the process of
/// its registry record, or the one that holds the lock of its ini file, which a daemon takes
/// before it listens. A listener of another account is refused by ipc::connect_peer already;
/// every error but an endpoint where nothing listens is reported.
pub async fn connect_dashboard(session: &Session) -> Result<Option<ipc::Stream>> {
	let endpoint = session.control_endpoint();
	let (stream, pid) = match ipc::connect_peer(&endpoint).await {
		Ok(connected) => connected,
		Err(e) if ipc::is_absent(&e) => return Ok(None),
		Err(e) => bail!("cannot connect to the dashboard at '{}': {}", endpoint, e),
	};
	let lock = shard_lock::lock_path(&session.ini_path);
	let (expected, dashboard) = match session.pid {
		Some(record_pid) => (Some(record_pid), format!("its registry record names the process {}", record_pid)),
		None => match shard_lock::holder(&session.ini_path) {
			Some(holder) => (Some(holder.pid), format!("'{}' names {}", lock.display(), holder)),
			None => (None, format!("no dashboard holds '{}'", lock.display())),
		},
	};
	if expected == Some(pid) {
		return Ok(Some(stream));
	}
	bail!(
		"the process {} listens on '{}', and it is not the dashboard of '{}': {}. Stop that process, then start the dashboard again",
		pid,
		endpoint,
		session.ini_path.display(),
		dashboard
	)
}

/// Whether the dashboard of the session listens on its endpoint, as connect_dashboard finds it.
async fn dashboard_listens(session: &Session) -> Result<bool> {
	Ok(connect_dashboard(session).await?.is_some())
}

/// Starts the daemon for the session when none runs, and waits until it listens. True when
/// it was started here, false when it was already running.
pub async fn ensure_daemon(session: &Session) -> Result<bool> {
	if dashboard_listens(session).await? {
		return Ok(false);
	}
	// the daemon reads the ini itself; a broken file is better reported here than in its log
	config::read(&session.ini_path)?;
	if let Some(holder) = shard_lock::holder(&session.ini_path) {
		bail!("'{}' is already open in {}", session.ini_path.display(), holder);
	}
	spawn::spawn_daemon(&session.ini_path).context("cannot start the dashboard daemon")?;
	let deadline = Instant::now() + Duration::from_secs(10);
	while !dashboard_listens(session).await? {
		if Instant::now() > deadline {
			bail!("the dashboard daemon did not start; see '{}'", session.log_path().display());
		}
		tokio::time::sleep(Duration::from_millis(100)).await;
	}
	Ok(true)
}

async fn start_and_attach(session: &Session, options: &Options) -> Result<()> {
	if options.attach && !dashboard_listens(session).await? {
		bail!("no dashboard daemon runs for '{}'", session.ini_path.display());
	}
	let started = ensure_daemon(session).await?;
	if options.detach {
		if started {
			println!("Started the dashboard for '{}'.", session.ini_path.display());
		} else {
			println!("The dashboard for '{}' is already running.", session.ini_path.display());
		}
	}
	if options.detach {
		return Ok(());
	}
	match client::attach(session).await? {
		client::Outcome::Detached => println!("Detached. The services keep running; run the same command to attach again."),
		client::Outcome::DaemonGone => println!("The dashboard daemon exited."),
	}
	Ok(())
}

fn main() -> Result<()> {
	let options = parse_args()?;
	let runtime = tokio::runtime::Runtime::new()?;
	runtime.block_on(async {
		if options.list {
			registry::print_list(&registry::running().await?);
			return Ok(());
		}
		if options.shutdown_all {
			return shutdown_all().await;
		}
		if options.mcp {
			return mcp::run(options.inis.clone()).await;
		}
		let target = options.ini.clone().expect("checked by parse_args");
		let session = resolve_session(&target, &options).await?;
		if options.endpoint {
			println!("{}", session.control_endpoint());
			Ok(())
		} else if options.daemon {
			run_daemon(session).await
		} else if options.shutdown {
			shutdown(&session).await
		} else if options.status {
			status(&session).await
		} else {
			start_and_attach(&session, &options).await
		}
	})
}
