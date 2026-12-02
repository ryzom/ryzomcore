<?php

error_reporting(E_ALL);
ini_set('display_errors', '0');
ini_set('log_errors', '1');

class SystemExit extends Exception {}
try {

$pageTitle = "Authenticate";
define('NEL_SETUP_PAGE', 'auth.php'); // the setup gate goes by this, see header.php
include('header.php');

require_once('config.php');

?>
			<div style="margin-left: auto; margin-right: auto; max-width: 512px;">

<?php $showForm = true; if ($_POST) { ?>

<?php
// Soft throttle: setup is the post-install privileged surface and has no
// account lockout elsewhere. Ten failures in five minutes is enough to stop
// bulk guessing without locking a lone operator out for long.
$now = time();
if (!isset($_SESSION['setup_auth_failures']) || !is_array($_SESSION['setup_auth_failures']))
	$_SESSION['setup_auth_failures'] = array();
$failures = array();
foreach ($_SESSION['setup_auth_failures'] as $ts) {
	if (($now - (int)$ts) < 300)
		$failures[] = (int)$ts;
}
$_SESSION['setup_auth_failures'] = $failures;
$setupThrottled = count($failures) >= 10;

// A post that another site makes the browser send is refused before it is
// counted: it cannot read the answer, so it is no guess, but counted it would
// lock the setup password for everyone (the session cookie does not come with
// it, so only the count below would see it). The browser says so in
// Sec-Fetch-Site; the Origin is compared only for browsers without it, as a
// proxy that sends its own Host (nginx and Apache do by default) makes it differ
// on every post, and some privacy settings send 'null'.
$setupCrossSite = isset($_SERVER['HTTP_SEC_FETCH_SITE']) && $_SERVER['HTTP_SEC_FETCH_SITE'] === 'cross-site';
if (!isset($_SERVER['HTTP_SEC_FETCH_SITE']) && isset($_SERVER['HTTP_ORIGIN']) && is_string($_SERVER['HTTP_ORIGIN']) && $_SERVER['HTTP_ORIGIN'] !== '') {
	$originParts = parse_url($_SERVER['HTTP_ORIGIN']);
	$originHost = (is_array($originParts) && isset($originParts['host']))
		? strtolower($originParts['host'] . (isset($originParts['port']) ? ':' . $originParts['port'] : '')) : '';
	$requestHost = strtolower(isset($_SERVER['HTTP_HOST']) ? (string)$_SERVER['HTTP_HOST'] : '');
	// the scheme is left out: behind a proxy that ends tls, the page sees http
	$setupCrossSite = ($originHost !== $requestHost);
}
if ($setupCrossSite)
	$setupThrottled = true;

// A request without the cookie starts a new session, and with it a new count:
// the attempts are counted in the NeL database as well, like the sign ins of
// the game and the account tool (tools/login_throttle.php, account 'setup').
// Before the upgrade that creates that table (setup version 16), and without a
// NeL database, the count of the session is all there is.
$throttleDb = null;
$throttleId = 0;
if (!$setupThrottled) {
	require_once('tools/account_common.php');
	require_once('tools/login_throttle.php');
	try {
		$throttleDb = getDatabase($cfg['db']['shard']['host'], $cfg['db']['shard']['port'], $cfg['db']['shard']['user'], $cfg['db']['shard']['pass'], $cfg['db']['shard']['name']);
		list($throttleId, $dbThrottled) = loginThrottleBegin($throttleDb, 'setup');
		if ($dbThrottled) {
			loginThrottleForget($throttleDb, $throttleId);
			$setupThrottled = true;
		}
	} catch (PDOException $e) {
		error_log('setup auth: the login throttle of the NeL database is not available: ' . $e->getMessage());
		$throttleDb = null;
	}
}

if ($setupThrottled) {
	if ($setupCrossSite)
		printalert("danger", "This form was not sent from a page of this site. Nothing was checked.");
	else
		printalert("danger", "Too many failed attempts. Please wait a few minutes and try again.");
} elseif (isset($_POST['nelSetupPassword']) && is_string($_POST['nelSetupPassword']) && hash_equals((string)$NEL_SETUP_PASSWORD, $_POST['nelSetupPassword'])) {

if ($throttleDb) {
	try {
		loginThrottleClear($throttleDb, 'setup');
	} catch (PDOException $e) {
		error_log('setup auth: login throttle clear failed: ' . $e->getMessage());
	}
}

// drop any session id the caller may have planted before auth
session_regenerate_id(true);
$_SESSION['nelSetupAuthenticated'] = 1;
unset($_SESSION['setup_auth_failures']);

printalert("success", "You are now authenticated");
$showForm = false;

?>
				<p>
					<a class="btn btn-primary" href="index.php">Continue</a>
				</p>

<?php } else {

$_SESSION['setup_auth_failures'][] = $now;
printalert("danger", "Invalid password");

} ?>

<?php } if ($showForm && empty($setupThrottled)) { ?>

				<form class="form" role="form" method="POST" action="" enctype="application/x-www-form-urlencoded">
					<div class="input-group">
						<label for="nelSetupPassword" class="sr-only">NeL Setup Password</label>
						<input type="password" class="form-control" id="nelSetupPassword" name="nelSetupPassword" placeholder="Password">
						<span class="input-group-btn">
							<input name="submit" type="submit" value="Authenticate" class="btn btn-primary">
						</span>
					</div>
				</form>

<?php } ?>

			</div>

<?php

include('footer.php');

}
catch (SystemExit $e) { /* do nothing */ }

?>
