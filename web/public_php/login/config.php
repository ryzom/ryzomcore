<?php

// This file contains all variables needed by other php scripts

// !! IMPORTANT !! keep these outside public webroot
// Set before anything else: the root config.php ends the request with the
// maintenance answer while an upgrade is pending, and r2_login.php logs
// that answer (and any error on the way) with this path.
$LogRelativePath = '../../logs/';

require_once dirname(__DIR__).'/config.php';
// the shared account name rule, enforced wherever an account is created
require_once dirname(__DIR__).'/tools/account_name.php';

// php 8.1 turned exception reporting on by default for mysqli: every
// `... or die(errorMsg...)` error path in this stack became unreachable,
// a failed connect or query surfaced as an uncaught-exception fatal with
// a stack trace instead of the intended protocol error line. This stack
// checks its results by hand; keep the classic reporting mode.
if (function_exists('mysqli_report'))
	mysqli_report(MYSQLI_REPORT_OFF);

// ----------------------------------------------------------------------------------------
// Variables for nel database access
// ----------------------------------------------------------------------------------------

if ($cfg['db']['shard']['host'] !=  $cfg['db']['ring']['host'])
	throw new Exception("Invalid configuration");

// where we can find the mysql database
$DBHost         = $cfg['db']['shard']['host'];
$DBPort         = $cfg['db']['shard']['port'];
$DBUserName     = $cfg['db']['shard']['user'];
$DBPassword     = $cfg['db']['shard']['pass'];
$DBName         = $cfg['db']['shard']['name'];

$RingDBUserName = $cfg['db']['ring']['user'];
$RingDBPassword = $cfg['db']['ring']['pass'];
$RingDBName     = $cfg['db']['ring']['name'];

// If true, the server will add automatically unknown user in the database
// (in nel.user, nel.permission, ring.ring_user and ring.characters
$AcceptUnknownUser = $ALLOW_UNKNOWN;
// If true, the login service automaticaly create a ring user and a editor character if needed
$AutoCreateRingInfo = $CREATE_RING;

// If true, clients that request &dbg=1 (development builds always do)
// receive the debug variant of the login error messages: the failing
// query, database host and user, and raw service result codes. Keep it
// off on any deployment reachable by players. Accounts with the :DEV:
// privilege get the debug detail without this switch for any error
// after their password has been verified; the switch only adds the
// pre-authentication errors, which anyone can trigger.
if (!isset($LoginAllowDbg))
	$LoginAllowDbg = false;

// The alert mail of the login (a privileged account logging in while its
// linked account is online) goes to $LoginAlertMailTo, from
// $LoginAlertMailFrom; set both in config_user.php to receive it. Empty, no
// mail is sent.
if (!isset($LoginAlertMailTo))
	$LoginAlertMailTo = '';
if (!isset($LoginAlertMailFrom))
	$LoginAlertMailFrom = '';

// stats_query.php: optional shared secret (query param or header). When set,
// a matching token grants access without relying on the private-network regex.
if (!isset($StatsQuerySecret))
	$StatsQuerySecret = isset($cfg['stats_query']['secret']) ? $cfg['stats_query']['secret'] : '';
// stats_query.php, stats.php and client_install.php: a regex matched against
// REMOTE_ADDR that opens the statistics viewer and the detailed error
// messages. Empty, the default, is no network: the viewer then takes the
// token only. Set it in config_user.php for your own network; behind a reverse
// proxy every visitor has the address of the proxy.
if (!isset($StatsPrivateNetwork))
	$StatsPrivateNetwork = isset($cfg['stats_query']['private_network'])
		? $cfg['stats_query']['private_network']
		: '';

/*
 * Connect with utf8mb4 so mysqli_real_escape_string and multi-byte
 * input agree. Call after every mysqli_connect in the login/ring stack.
 */
function nel_mysqli_set_charset($link)
{
	if ($link)
		@mysqli_set_charset($link, 'utf8mb4');
	return $link;
}

?>
