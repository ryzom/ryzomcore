<?php

/*
 * Failed sign ins and registrations kept in the NeL database (table
 * login_failure, nel_00009.sql), so that password guessing is limited by
 * account and by address however many sessions or connections the guesser
 * uses. The login script (login/r2_login.php) and the account tool share it.
 *
 * Functions only, on a PDO connection to the NeL database. An attempt is
 * written before it is counted, so that requests sent together cannot all pass
 * the count before any of them is written.
 */

// A sign in is refused while, in the last 15 minutes, its account has failed
// 10 times from its address, 100 times from any address, or its address has
// failed 30 times for any login. A sign in that succeeds clears the failures
// of its account from its address.
define('LOGIN_THROTTLE_WINDOW', 900);
define('LOGIN_THROTTLE_PER_ACCOUNT_AND_ADDRESS', 10);
define('LOGIN_THROTTLE_PER_ACCOUNT', 100);
define('LOGIN_THROTTLE_PER_ADDRESS', 30);

// A registration is refused after 5 from the same address in the last hour.
define('REGISTER_THROTTLE_WINDOW', 3600);
define('REGISTER_THROTTLE_PER_ADDRESS', 5);

// Rows are dropped a day after they were written.
define('LOGIN_THROTTLE_KEEP', 86400);

// The limit of an account from all addresses does not apply to an address
// that signed in to that account in the last 30 days: others cannot keep the
// owner out by failing 100 times from 10 addresses.
define('LOGIN_THROTTLE_KNOWN_KEEP', 30 * 86400);

/**
 * The address of this request as counted: an IPv6 address by its /64, which
 * one host usually has whole.
 */
function loginThrottleAddress()
{
	$address = isset($_SERVER['REMOTE_ADDR']) ? (string)$_SERVER['REMOTE_ADDR'] : '';
	$bin = @inet_pton($address);
	if ($bin === false)
		return substr($address, 0, 48);
	if (strlen($bin) == 16) {
		if (substr($bin, 0, 12) === str_repeat("\0", 10) . "\xff\xff")
			return inet_ntop(substr($bin, 12)); // IPv4 mapped
		return inet_ntop(substr($bin, 0, 8) . str_repeat("\0", 8)) . '/64';
	}
	return inet_ntop($bin);
}

function loginThrottleAddressIsLoopback()
{
	$address = isset($_SERVER['REMOTE_ADDR']) ? (string)$_SERVER['REMOTE_ADDR'] : '';
	return $address === '::1' || preg_match('/^(::ffff:)?127\.[0-9]+\.[0-9]+\.[0-9]+$/D', $address) === 1;
}

/**
 * The account that a login names, as counted: "uid:<UId>" of the account the
 * user table finds for it, whatever its case or the characters the collation
 * of that table ignores, or '' for a name that has no account (those are
 * counted by address only).
 */
function loginThrottleAccount($db, $login)
{
	$stmt = $db->prepare('SELECT UId FROM user WHERE Login = :login LIMIT 1');
	$stmt->execute(array(':login' => (string)$login));
	$uid = $stmt->fetchColumn();
	return $uid === false ? '' : 'uid:' . (int)$uid;
}

function loginThrottleInsert($db, $kind, $account)
{
	$now = time();
	$stmt = $db->prepare('INSERT INTO login_failure (kind, account, address, at) VALUES (:kind, :account, :address, :at)');
	$stmt->execute(array(':kind' => $kind, ':account' => $account, ':address' => loginThrottleAddress(), ':at' => $now));
	$id = (int)$db->lastInsertId();
	// keep the table small: the old rows go a few at a time
	$stmt = $db->prepare("DELETE FROM login_failure WHERE ((kind <> 'success' AND at < :before) OR (kind = 'success' AND at < :knownBefore)) LIMIT 100");
	$stmt->execute(array(':before' => $now - LOGIN_THROTTLE_KEEP, ':knownBefore' => $now - LOGIN_THROTTLE_KNOWN_KEEP));
	return $id;
}

function loginThrottleCount($db, $kind, $where, $params, $since)
{
	$stmt = $db->prepare('SELECT COUNT(*) FROM login_failure WHERE kind = :kind AND ' . $where . ' AND at >= :since');
	$stmt->execute(array_merge($params, array(':kind' => $kind, ':since' => $since)));
	return (int)$stmt->fetchColumn();
}

/**
 * Writes a sign in attempt of $account (loginThrottleAccount) and tells
 * whether it is to be refused. Returns array(id, refused). A refused attempt
 * is not a guess: the caller drops it with loginThrottleForget(). An attempt
 * that fails on its password or name stays; one that succeeds is cleared with
 * loginThrottleClear(), and one refused for another reason is dropped.
 */
function loginThrottleBegin($db, $account)
{
	$id = loginThrottleInsert($db, 'login', $account);
	$since = time() - LOGIN_THROTTLE_WINDOW;
	$address = loginThrottleAddress();
	// this attempt is counted too, so the limits are passed when exceeded;
	// the limit of an address leaves loopback out: every program of the machine
	// (and a page in its browser) shares that address, and would lock the logins
	// of the developer who runs a shard there
	$refused = !loginThrottleAddressIsLoopback()
		&& loginThrottleCount($db, 'login', 'address = :address', array(':address' => $address), $since) > LOGIN_THROTTLE_PER_ADDRESS;
	if (!$refused && $account !== '') {
		$refused = loginThrottleCount($db, 'login', 'account = :account AND address = :address', array(':account' => $account, ':address' => $address), $since) > LOGIN_THROTTLE_PER_ACCOUNT_AND_ADDRESS;
		if (!$refused
			&& loginThrottleCount($db, 'success', 'account = :account AND address = :address', array(':account' => $account, ':address' => $address), time() - LOGIN_THROTTLE_KNOWN_KEEP) == 0)
			$refused = loginThrottleCount($db, 'login', 'account = :account', array(':account' => $account), $since) > LOGIN_THROTTLE_PER_ACCOUNT;
	}
	return array($id, $refused);
}

function loginThrottleForget($db, $id)
{
	$stmt = $db->prepare('DELETE FROM login_failure WHERE id = :id');
	$stmt->execute(array(':id' => (int)$id));
}

function loginThrottleClear($db, $account)
{
	if ($account === '')
		return;
	$stmt = $db->prepare("DELETE FROM login_failure WHERE (kind = 'login' OR kind = 'success') AND account = :account AND address = :address");
	$stmt->execute(array(':account' => $account, ':address' => loginThrottleAddress()));
	// this address is now known to the account (LOGIN_THROTTLE_KNOWN_KEEP)
	loginThrottleInsert($db, 'success', $account);
}

/**
 * Writes a registration attempt from the address of this request and tells
 * whether it is to be refused. Returns array(id, refused); a refused attempt
 * is dropped with loginThrottleForget(), every other one stays and counts.
 */
function registerThrottleBegin($db)
{
	$id = loginThrottleInsert($db, 'register', '');
	$refused = loginThrottleCount($db, 'register', 'address = :address', array(':address' => loginThrottleAddress()), time() - REGISTER_THROTTLE_WINDOW) > REGISTER_THROTTLE_PER_ADDRESS;
	return array($id, $refused);
}

/* end of file */
