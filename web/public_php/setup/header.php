<?php

$NEL_SETUP_SESSION = true;

// pages of another site cannot show these in a frame and have them clicked
header('X-Frame-Options: SAMEORIGIN');
header("Content-Security-Policy: frame-ancestors 'self'");

// This session is what stands between a visitor and the installer. Keep the
// cookie out of reach of page script and off cross site posts, and ask for
// the secure flag when the request arrived over tls.
ini_set('session.cookie_httponly', '1');
ini_set('session.use_only_cookies', '1');
ini_set('session.cookie_samesite', 'Lax');
// a session id that this server did not hand out is replaced, so nobody can
// pick the id of a session that someone else then signs in with
ini_set('session.use_strict_mode', '1');
if ((isset($_SERVER['HTTPS']) && $_SERVER['HTTPS'] !== '' && strtolower($_SERVER['HTTPS']) !== 'off')
	|| (isset($_SERVER['SERVER_PORT']) && $_SERVER['SERVER_PORT'] == 443)) {
	ini_set('session.cookie_secure', '1');
}

// Operators can drop public_php/setup.disabled next to the generated
// config.php to lock the installer and upgrade UI after go-live. This is
// opt-in only: after a normal install the setup password (auth.php) is the
// gate, and upgrades must stay reachable without deleting a lock file.
// The upgrade-pending 503 in public config.php only exempts setup scripts;
// it does not clear setup.disabled — so auto-creating that file on install
// would brick upgrade.php until someone removed it by hand.
if (file_exists(dirname(__DIR__) . '/setup.disabled')) {
	header('HTTP/1.1 403 Forbidden');
	header('Content-Type: text/plain; charset=utf-8');
	echo "Setup is disabled on this host.\n";
	echo "Remove public_php/setup.disabled to run install or upgrade again.\n";
	throw new SystemExit();
}

// Before the install there is no setup password yet, and whoever runs the
// installer first picks the database server, the setup password and the
// administrator account. The installer is served to this machine, and to
// another machine only after the operator has put an install key of at least
// 16 characters in private_php/setup_install_key.txt (beside public_php,
// outside the web root) and the visitor has typed it.
function setup_addr_is_loopback($addr)
{
	return $addr === '::1' || preg_match('/^(::ffff:)?127\.[0-9]+\.[0-9]+\.[0-9]+$/D', $addr) === 1;
}

function setup_request_is_local()
{
	// a web server that takes the client address from a request header (as
	// mod_remoteip or real_ip do for a trusted proxy) lets the request choose
	// REMOTE_ADDR; the local end of the connection it cannot choose
	if (!setup_addr_is_loopback(isset($_SERVER['REMOTE_ADDR']) ? (string)$_SERVER['REMOTE_ADDR'] : '')
		|| !setup_addr_is_loopback(isset($_SERVER['SERVER_ADDR']) ? (string)$_SERVER['SERVER_ADDR'] : ''))
		return false;
	// and a local host name: a page of another site that points its own name
	// at 127.0.0.1 (DNS rebinding) reaches this server from this machine too,
	// with its own name in Host, and can then read the answers
	$host = strtolower(isset($_SERVER['HTTP_HOST']) ? (string)$_SERVER['HTTP_HOST'] : '');
	$host = preg_replace('/:[0-9]+$/', '', $host);
	return $host === 'localhost' || $host === '127.0.0.1' || $host === '[::1]';
}

// The install key, or '' when there is none or it is not usable, with the
// reason in $problem: a key is printable ASCII, at least 16 characters (a file
// saved as UTF-16, as PowerShell's > writes it, is not).
function setup_install_key(&$problem)
{
	$problem = '';
	$file = dirname(dirname(__DIR__)) . '/private_php/setup_install_key.txt';
	if (!is_file($file))
		return '';
	$key = (string)@file_get_contents($file);
	if (substr($key, 0, 3) === "\xEF\xBB\xBF")
		$key = substr($key, 3); // UTF-8 byte order mark
	$key = trim($key);
	if (!preg_match('/^[\x21-\x7E]{16,}$/D', $key)) {
		$problem = 'The install key in <code>private_php/setup_install_key.txt</code> cannot be used: it must be at least 16 printable ASCII characters without spaces, saved as plain ASCII or UTF-8.';
		return '';
	}
	return $key;
}

function setup_install_gate_page($message, $showForm)
{
	header('HTTP/1.1 403 Forbidden');
	header('Cache-Control: no-store');
?><!DOCTYPE html>
<html lang="en">
	<head>
		<meta charset="utf-8">
		<meta name="viewport" content="width=device-width, initial-scale=1">
		<title>Ryzom Core | Install</title>
		<link href="css/bootstrap.min.css" rel="stylesheet">
	</head>
	<body>
		<div style="margin-left: auto; margin-right: auto; padding-left: 24px; padding-right: 24px; padding-bottom: 24px; max-width: 640px;">
			<div class="page-header">
				<h1>Ryzom Core <small>Install</small></h1>
			</div>
			<?php print $message; ?>
<?php if ($showForm) { ?>
			<form class="form" role="form" method="POST" action="install.php" enctype="application/x-www-form-urlencoded">
				<div class="input-group">
					<label for="nelSetupInstallKey" class="sr-only">Install key</label>
					<input type="password" class="form-control" id="nelSetupInstallKey" name="nelSetupInstallKey" placeholder="Install key">
					<span class="input-group-btn">
						<input type="submit" value="Continue" class="btn btn-primary">
					</span>
				</div>
			</form>
<?php } ?>
		</div>
	</body>
</html>
<?php
}

// Which page runs, as the page that includes this header names itself. The
// server's SCRIPT_NAME is not that: on some FastCGI setups it keeps what the
// request put after the script, and the last part of /setup/index.php/auth.php
// names a page that does not run. A page that does not say is none of the two
// pages the gates below let through.
$setupPage = defined('NEL_SETUP_PAGE') ? NEL_SETUP_PAGE : '';

if (file_exists( '../config.php')) {
	session_start();
	if ((!isset($_SESSION['nelSetupAuthenticated'])) || $_SESSION['nelSetupAuthenticated'] != 1) {
		if ($setupPage !== "auth.php") {
			header("Cache-Control: max-age=1");
			header('Location: auth.php', true, 303);
			throw new SystemExit();
		}
	}
} else {
	session_start();
	if (!setup_request_is_local() && (!isset($_SESSION['nelSetupInstallKey']) || $_SESSION['nelSetupInstallKey'] !== 1)) {
		$installKey = setup_install_key($installKeyProblem);
		$intro = '<p>This site is not installed yet. The installer is served to the server itself: open <code>/setup/</code> there through <code>localhost</code>, or run <code>php setup/setup_cli.php install</code> in the public PHP folder.</p>';
		if ($installKey === '') {
			$keyProblem = ($installKeyProblem !== '') ? '<div class="alert alert-danger" role="alert">' . $installKeyProblem . '</div>' : '';
			setup_install_gate_page($keyProblem . $intro . '<p>To install from another machine, put an install key of at least 16 characters in <code>private_php/setup_install_key.txt</code> on the server (beside <code>public_php</code>, outside the web root), then reload this page.</p>', false);
			throw new SystemExit();
		}
		if (isset($_POST['nelSetupInstallKey']) && is_string($_POST['nelSetupInstallKey']) && hash_equals($installKey, $_POST['nelSetupInstallKey'])) {
			session_regenerate_id(true);
			$_SESSION['nelSetupInstallKey'] = 1;
			header("Cache-Control: max-age=1");
			header('Location: install.php', true, 303);
			throw new SystemExit();
		}
		$wrongKey = isset($_POST['nelSetupInstallKey']) ? '<div class="alert alert-danger" role="alert">Wrong install key.</div>' : '';
		setup_install_gate_page($wrongKey . $intro . '<p>To install from this machine, type the install key that is in <code>private_php/setup_install_key.txt</code> on the server.</p>', true);
		throw new SystemExit();
	}
	// the install form carries this token: a post that another site makes the
	// browser send arrives without the session, so without the token
	if (!isset($_SESSION['nelSetupInstallToken']) || !is_string($_SESSION['nelSetupInstallToken']))
		$_SESSION['nelSetupInstallToken'] = bin2hex(random_bytes(32));
	if ($setupPage !== "install.php") {
		header("Cache-Control: max-age=1");
		header('Location: install.php', true, 303);
		throw new SystemExit();
	}
}

?><!DOCTYPE html>
<html lang="en">
	<head>
		<meta charset="utf-8">
		<meta http-equiv="X-UA-Compatible" content="IE=edge">
		<meta name="viewport" content="width=device-width, initial-scale=1">
		<title>Ryzom Core | <?php print(htmlentities($pageTitle)); ?></title>
		<link href="css/bootstrap.min.css" rel="stylesheet">
	</head>

<?php
function printalert($type, $message) {
	// Bootstrap alert class only; refuse anything else so a caller cannot
	// open an attribute. Message is trusted to already contain intended
	// htmlentities() fragments from the install steps.
	$allowed = array('success', 'info', 'warning', 'danger');
	if (!in_array($type, $allowed, true))
		$type = 'info';
	print '<div class="alert alert-' . $type . '" role="alert">';
	print $message;
	print '</div>';
}
function is__writable($path) {
	if ($path[strlen($path) - 1] == '/' || $path[strlen($path) - 1] == '\\') {
		return is__writable($path.uniqid(mt_rand()).'.tmp');
	}

	if (file_exists($path)) {
		if (!($f = @fopen($path, 'r+'))) {
			return false;
		}
		fclose($f);
		return true;
	}

	if (!($f = @fopen($path, 'w'))) {
		return false;
	}
	fclose($f);
	unlink($path);
	return true;
}
function validate_writable($continue, $path) {
	if (!is__writable($path)) {
		printalert("danger", "Failed to get write permissions on " . htmlentities($path));
		return false;
	}
	return $continue;
}
// The names of the databases that create_use_database() created in this
// request. A database that exists already makes the creation fail, so the
// install never works in one it did not create.
$installCreatedDatabases = array();
function create_use_database($continue_r, $con, $database) {
	global $installCreatedDatabases;
	$continue = $continue_r;
	if ($continue) {
		$sql = "CREATE DATABASE `" . mysqli_real_escape_string($con, $database) . "` DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;";
		if (mysqli_query($con, $sql)) {
			$installCreatedDatabases[] = $database;
			printalert("success", "Database <em>" . htmlentities($database) . "</em> created");
		} else {
			printalert("danger", "Error creating <em>" . htmlentities($database) . "</em> database: " . htmlentities(mysqli_error($con)));
			$continue = false;
		}
	}
	if ($continue) {
		$sql = "USE `" . mysqli_real_escape_string($con, $database) . "`;";
		if (mysqli_query($con, $sql)) {
			printalert("success", "Database <em>" . htmlentities($database) . "</em> selected");
		} else {
			printalert("danger", "Error selecting <em>" . htmlentities($database) . "</em> database: " . htmlentities(mysqli_error($con)));
			$continue = false;
		}
	}
	return $continue;
}
// update_database_structure / update_database_configure moved to
// database.php: they are database helpers that database.php's own
// upgrade functions call, and setup_cli.php includes database.php
// without this page header.
?>

	<body>
		<div style="margin-left: auto; margin-right: auto; padding-left: 24px; padding-right: 24px; padding-bottom: 24px; max-width: 1024px;">

			<div class="page-header">
				<h1>Ryzom Core <small><?php print(htmlentities($pageTitle)); ?></small></h1>
			</div>

<?php

$continue = true;

// Change to root directory
if (!chdir("../")) {
	printalert("danger", "Cannot change to public PHP root directory");
	$continue = false;
}

?>

<!-- --------------------------------------------------------------- -->
