<?php

// Account Management Tool - Configuration
// Reuses the shared config from the setup directory

// run through index.php only: opened directly, a page stops here
if (!defined('NEL_ACCOUNT_TOOL'))
	exit;

require_once(dirname(dirname(__FILE__)) . '/config.php');
// the shared account name rule, enforced wherever an account is created
require_once(dirname(dirname(__FILE__)) . '/tools/account_name.php');
// the database connection, the password functions and the account creation
// that the setup shares with this tool
require_once(dirname(dirname(__FILE__)) . '/tools/account_common.php');
// the failed sign ins and registrations, counted with the login script
require_once(dirname(dirname(__FILE__)) . '/tools/login_throttle.php');
// what the permission rows of an account give it on a shard, the rule the
// login script goes by
require_once(dirname(dirname(__FILE__)) . '/tools/shard_access.php');

// NEL shard database (contains `user`, `domain`, `shard`, `permission` tables)
$nel_db_host = $cfg['db']['shard']['host'];
$nel_db_port = $cfg['db']['shard']['port'];
$nel_db_user = $cfg['db']['shard']['user'];
$nel_db_pass = $cfg['db']['shard']['pass'];
$nel_db_name = $cfg['db']['shard']['name'];

// Ring domain database (contains `ring_users`, `characters`, `sessions`, `session_participant` tables)
$ring_db_host = $cfg['db']['ring']['host'];
$ring_db_port = $cfg['db']['ring']['port'];
$ring_db_user = $cfg['db']['ring']['user'];
$ring_db_pass = $cfg['db']['ring']['pass'];
$ring_db_name = $cfg['db']['ring']['name'];

/**
 * Get a PDO connection to the NEL shard database.
 */
function getNelDatabase()
{
	global $nel_db_host, $nel_db_port, $nel_db_user, $nel_db_pass, $nel_db_name;
	return getDatabase($nel_db_host, $nel_db_port, $nel_db_user, $nel_db_pass, $nel_db_name);
}

/**
 * True when $name is a safe MySQL database identifier for use in a DSN.
 * domain.ring_db_name is operator-controlled; still refuse separators that
 * would rewrite the PDO DSN (e.g. "x;host=evil").
 */
function isSafeDatabaseName($name)
{
	// D: without it, $ also matches before a final newline ("ring_x\n")
	return is_string($name) && (bool)preg_match('/^[A-Za-z0-9_$]{1,64}$/D', $name);
}

/**
 * Get a PDO connection to a ring domain database by name.
 */
function getRingDatabase($ringDbName = null)
{
	global $ring_db_host, $ring_db_port, $ring_db_user, $ring_db_pass, $ring_db_name;
	$name = $ringDbName ? $ringDbName : $ring_db_name;
	if (!isSafeDatabaseName($name)) {
		throw new PDOException('Invalid ring database name');
	}
	return getDatabase($ring_db_host, $ring_db_port, $ring_db_user, $ring_db_pass, $name);
}

/**
 * Include the Ring Session Manager PHP interface for RSM RPC calls.
 * These files provide CRingSessionManagerWeb which communicates with the
 * RSM service via a custom binary socket protocol.
 *
 * The ring scripts use relative includes, so we add the ring and tools
 * directories to the include path before loading them.
 */
$_accountIncludePath = get_include_path();
set_include_path(
	dirname(dirname(__FILE__)) . '/ring' . PATH_SEPARATOR .
	dirname(dirname(__FILE__)) . '/tools' . PATH_SEPARATOR .
	dirname(dirname(__FILE__)) . PATH_SEPARATOR .
	$_accountIncludePath
);
require_once('nel_message.php');
require_once('ring_session_manager_itf.php');
set_include_path($_accountIncludePath);
unset($_accountIncludePath);

/**
 * Callback handler for RSM session actions (close, invite, remove, kick).
 * Captures the result code and message from the RSM response.
 */
class AccountRSMCallback extends CRingSessionManagerWeb
{
	public $resultCode = -1;
	public $resultString = '';
	public $sessionId = 0;

	function invokeResult($userId, $resultCode, $resultString)
	{
		$this->resultCode = $resultCode;
		$this->resultString = $resultString;
	}

	function scheduleSessionResult($charId, $sessionId, $result, $resultString)
	{
		$this->resultCode = $result;
		$this->resultString = $resultString;
		$this->sessionId = $sessionId;
	}
}

/**
 * Connect to the Ring Session Manager for a given domain.
 * Returns an AccountRSMCallback object on success, or false on failure.
 *
 * @param string $sessionManagerAddress  "host:port" from the domain table
 * @return AccountRSMCallback|false
 */
function connectToRSM($sessionManagerAddress)
{
	if (empty($sessionManagerAddress) || !is_string($sessionManagerAddress)) {
		return false;
	}
	// domain.session_manager_address is operator config, but this process
	// opens a TCP socket to whatever is stored. Keep host:port forms that
	// cannot smuggle path/control characters into fsockopen.
	if (!preg_match('/^([A-Za-z0-9._-]+):([0-9]{1,5})$/', $sessionManagerAddress, $m)) {
		return false;
	}
	$host = $m[1];
	$port = (int)$m[2];
	if ($port < 1 || $port > 65535) {
		return false;
	}
	$rsm = new AccountRSMCallback();
	$res = '';
	$rsm->connect($host, $port, $res);
	if ($res !== '') {
		return false;
	}
	return $rsm;
}

/**
 * Check if a privilege string contains a specific privilege.
 * Matches the server-side havePriv() logic: privileges are stored as
 * colon-delimited strings like ":DEV:SGM:GM:" and checked via substring match.
 *
 * @param string $privileges  The user's privilege string (e.g. ":DEV:SGM:")
 * @param string $priv        The privilege to check for (e.g. ":DEV:")
 * @return bool
 */
function hasPriv($privileges, $priv)
{
	if ($privileges === null || $privileges === '' || $priv === null || $priv === '') {
		return false;
	}
	$privileges = (string)$privileges;
	$priv = (string)$priv;
	// Frame both sides as :CODE: so a check for :G: cannot match inside :SG:
	// when storage is messy, and a bare CODE still matches a framed store.
	if ($priv[0] !== ':') {
		$priv = ':' . $priv;
	}
	if (substr($priv, -1) !== ':') {
		$priv .= ':';
	}
	if ($privileges === '' || $privileges[0] !== ':') {
		$privileges = ':' . $privileges;
	}
	if (substr($privileges, -1) !== ':') {
		$privileges .= ':';
	}
	return strpos($privileges, $priv) !== false;
}

/**
 * Check if a privilege string contains any of the given privileges.
 *
 * @param string $privileges  The user's privilege string
 * @param array  $privList    Array of privilege strings to check
 * @return bool
 */
function hasAnyPriv($privileges, $privList)
{
	foreach ($privList as $priv) {
		if (hasPriv($privileges, $priv)) {
			return true;
		}
	}
	return false;
}

/**
 * Simple per-session throttle for the password checks of a signed-in session
 * (password and e-mail changes) and for registration attempts. Returns true
 * when the caller should refuse the attempt. Sign ins, and registrations by
 * address, are counted in the database (tools/login_throttle.php), which a new
 * session does not reset.
 *
 * @param string $bucket  Session key suffix (register, password)
 */
function accountActionThrottled($bucket = 'login')
{
	$key = 'account_throttle_' . $bucket;
	$now = time();
	$window = 300; // 5 minutes
	$maxAttempts = ($bucket === 'register') ? 5 : 10;
	if (!isset($_SESSION[$key]) || !is_array($_SESSION[$key])) {
		$_SESSION[$key] = array();
	}
	$kept = array();
	foreach ($_SESSION[$key] as $ts) {
		if (($now - (int)$ts) < $window) {
			$kept[] = (int)$ts;
		}
	}
	$_SESSION[$key] = $kept;
	return count($kept) >= $maxAttempts;
}

function accountActionRecordFailure($bucket = 'login')
{
	$key = 'account_throttle_' . $bucket;
	if (!isset($_SESSION[$key]) || !is_array($_SESSION[$key])) {
		$_SESSION[$key] = array();
	}
	$_SESSION[$key][] = time();
}

function accountActionClearFailures($bucket = 'login')
{
	unset($_SESSION['account_throttle_' . $bucket]);
}

/**
 * Known privilege codes used by this tool and the shard.
 */
function knownPrivilegeCodes()
{
	return array('DEV', 'SGM', 'GM', 'VG', 'SG', 'G', 'EM', 'EG', 'CM', 'OBSERVER', 'PR');
}

/**
 * Codes that must not be handed out as default_privileges for self-registration.
 * Settings holders with :DEV: can still assign them through the admin page.
 */
function highRiskPrivilegeCodes()
{
	return array('DEV', 'SGM', 'GM', 'EM', 'EG', 'SG', 'VG');
}

/**
 * Normalise a privilege string to :CODE:CODE: form, keeping only known codes.
 * Returns empty string for empty input. Unknown tokens are dropped.
 *
 * @param string $privileges
 * @param array|null $allowed  subset of known codes, or null for all known
 * @return string
 */
function sanitizePrivilegeString($privileges, $allowed = null)
{
	if ($privileges === null || $privileges === '') {
		return '';
	}
	$known = knownPrivilegeCodes();
	if ($allowed === null) {
		$allowed = $known;
	}
	$codes = parsePrivileges($privileges);
	$valid = array();
	foreach ($codes as $code) {
		$up = strtoupper($code);
		if (in_array($up, $known, true) && in_array($up, $allowed, true)) {
			if (!in_array($up, $valid, true)) {
				$valid[] = $up;
			}
		}
	}
	return !empty($valid) ? ':' . implode(':', $valid) . ':' : '';
}

/**
 * True when a privilege string is empty or only known colon-delimited codes.
 */
function isValidPrivilegeSetting($value)
{
	if ($value === '' || $value === null) {
		return true;
	}
	if (!is_string($value) || strlen($value) > 255) {
		return false;
	}
	// Must look like :CODE:CODE: with only known codes
	if (!preg_match('/^(:[A-Za-z0-9]+)+:$/D', $value)) {
		return false;
	}
	foreach (parsePrivileges($value) as $code) {
		if (!in_array(strtoupper($code), knownPrivilegeCodes(), true)) {
			return false;
		}
	}
	return true;
}

/**
 * A short value that changes with the stored password hash, kept in the
 * session of the account that signed in (see refreshAccountSession).
 */
function accountPasswordTag($passwordHash)
{
	return substr(hash('sha256', 'account-session:' . (string)$passwordHash), 0, 32);
}

/**
 * Seconds a signed-in session lasts without a request, and in all.
 */
function accountSessionIdleLimit()
{
	return 3600;
}

function accountSessionLifetimeLimit()
{
	return 12 * 3600;
}

/**
 * Give the session a new id and a new form token. Called whenever the
 * session changes identity (sign in, registration, view as, exit view,
 * password change), so a session id or form token known before the change
 * is worth nothing after it.
 */
function accountRegenerateSession()
{
	session_regenerate_id(true);
	unset($_SESSION['csrf_token']);
}

/**
 * Put a signed-in account into a fresh session.
 *
 * @param array $user  Row from the `user` table (UId, Login, Email, Privilege, Password)
 */
function accountSignIn($user)
{
	accountRegenerateSession();
	$_SESSION['account_uid'] = (int)$user['UId'];
	$_SESSION['account_login'] = $user['Login'];
	$_SESSION['account_email'] = $user['Email'];
	$_SESSION['account_privilege'] = isset($user['Privilege']) ? $user['Privilege'] : '';
	$_SESSION['account_password_tag'] = accountPasswordTag($user['Password']);
	$_SESSION['account_signed_in_at'] = time();
	$_SESSION['account_last_request_at'] = time();
}

/**
 * False when a signed-in session has been idle or open for too long;
 * otherwise notes this request.
 */
function accountSessionFresh()
{
	$now = time();
	$signedInAt = isset($_SESSION['account_signed_in_at']) ? (int)$_SESSION['account_signed_in_at'] : 0;
	$lastRequestAt = isset($_SESSION['account_last_request_at']) ? (int)$_SESSION['account_last_request_at'] : 0;
	if ($now - $signedInAt > accountSessionLifetimeLimit() || $now - $lastRequestAt > accountSessionIdleLimit()) {
		return false;
	}
	$_SESSION['account_last_request_at'] = $now;
	return true;
}

/**
 * Reload Privilege (and identity fields) from the database into the session.
 * Privilege is otherwise sticky until re-login, so a demoted GM would keep
 * the admin UI for the life of the cookie.
 *
 * @return bool false if the account no longer exists, or the password of
 *              the account that signed in has changed since
 */
function refreshAccountSession()
{
	if (empty($_SESSION['account_uid'])) {
		return false;
	}
	try {
		$db = getNelDatabase();
		// When viewing as another user, refresh that account's privileges;
		// the admin's own id lives in impersonate_admin_uid.
		$uid = (int)$_SESSION['account_uid'];
		$stmt = $db->prepare('SELECT UId, Login, Email, Privilege, Password FROM user WHERE UId = :uid');
		$stmt->execute(array(':uid' => $uid));
		$user = $stmt->fetch();
		if (!$user) {
			return false;
		}
		// The session ends when the password of the account that signed in
		// changes, so a session opened with a stolen password does not
		// outlive the owner's new one.
		$signedInPassword = $user['Password'];
		if (isImpersonating()) {
			$stmt = $db->prepare('SELECT Password FROM user WHERE UId = :uid');
			$stmt->execute(array(':uid' => (int)$_SESSION['impersonate_admin_uid']));
			$admin = $stmt->fetch();
			if (!$admin) {
				return false;
			}
			$signedInPassword = $admin['Password'];
		}
		if (!isset($_SESSION['account_password_tag']) || !is_string($_SESSION['account_password_tag'])
			|| !hash_equals(accountPasswordTag($signedInPassword), $_SESSION['account_password_tag'])) {
			return false;
		}
		$_SESSION['account_login'] = $user['Login'];
		$_SESSION['account_email'] = $user['Email'];
		$_SESSION['account_privilege'] = isset($user['Privilege']) ? $user['Privilege'] : '';
		return true;
	} catch (PDOException $e) {
		// Keep the session values on a transient DB error; the page will
		// still fail its own queries if the outage continues.
		return true;
	}
}

/**
 * Check if the current session user has admin privileges.
 * Uses the `admin_privileges` setting (default: :DEV:SGM:GM:).
 */
function isAdmin()
{
	$priv = isset($_SESSION['account_privilege']) ? $_SESSION['account_privilege'] : '';
	$adminPrivs = getSetting('admin_privileges', ':DEV:SGM:GM:');
	$adminCodes = parsePrivileges($adminPrivs);
	foreach ($adminCodes as $code) {
		if (hasPriv($priv, ':' . $code . ':')) {
			return true;
		}
	}
	return false;
}

/**
 * Check if the current session user has the settings privilege.
 * Uses the `settings_privilege` setting (default: :DEV:).
 */
function canEditSettings()
{
	$priv = isset($_SESSION['account_privilege']) ? $_SESSION['account_privilege'] : '';
	$settingsPrivs = getSetting('settings_privilege', ':DEV:');
	$settingsCodes = parsePrivileges($settingsPrivs);
	foreach ($settingsCodes as $code) {
		if (hasPriv($priv, ':' . $code . ':')) {
			return true;
		}
	}
	return false;
}

/**
 * Parse a privilege string into an array of individual privilege names.
 *
 * @param string $privileges  e.g. ":DEV:SGM:GM:"
 * @return array              e.g. array("DEV", "SGM", "GM")
 */
function parsePrivileges($privileges)
{
	if (empty($privileges)) {
		return array();
	}
	$parts = explode(':', $privileges);
	$result = array();
	foreach ($parts as $part) {
		$part = trim($part);
		if ($part !== '') {
			$result[] = $part;
		}
	}
	return $result;
}

/**
 * Privilege rank order, highest to lowest.
 * Matches server-side: DEV > SGM > EM > GM > EG > VG > SG > G > OBSERVER > PR
 */
function privRank($code)
{
	$ranks = array(
		'DEV' => 100,
		'SGM' => 90,
		'EM' => 80,
		'GM' => 70,
		'EG' => 60,
		'VG' => 50,
		'SG' => 40,
		'G' => 30,
		'CM' => 25,
		'OBSERVER' => 20,
		'PR' => 10,
	);
	return isset($ranks[$code]) ? $ranks[$code] : 0;
}

/**
 * Get the highest privilege rank from a privilege string.
 */
function highestPrivRank($privileges)
{
	$codes = parsePrivileges($privileges);
	$max = 0;
	foreach ($codes as $code) {
		$r = privRank($code);
		if ($r > $max) { $max = $r; }
	}
	return $max;
}

/**
 * Check if the current user can edit a target user based on privilege hierarchy.
 * A user can only edit users with strictly lower privilege rank.
 */
function canEditUser($targetPrivilege)
{
	$myPriv = isset($_SESSION['account_privilege']) ? $_SESSION['account_privilege'] : '';
	$myRank = highestPrivRank($myPriv);
	$targetRank = highestPrivRank($targetPrivilege);
	return $myRank > $targetRank;
}

/**
 * Get a human-readable label for a privilege code.
 */
function privilegeLabel($code)
{
	$labels = array(
		'DEV' => 'Developer',
		'SGM' => 'Senior GM',
		'GM' => 'Game Master',
		'VG' => 'Venue Guardian',
		'SG' => 'Senior Guide',
		'G' => 'Guide',
		'EM' => 'Event Manager',
		'EG' => 'Event Guide',
		'CM' => 'Community Manager',
		'OBSERVER' => 'Observer',
		'PR' => 'Press',
	);
	return isset($labels[$code]) ? $labels[$code] : $code;
}

/**
 * Get a setting value from the database, with a fallback default.
 */
function getSetting($key, $default = '')
{
	try {
		$db = getNelDatabase();
		$stmt = $db->prepare('SELECT value FROM setting WHERE setting = :key');
		$stmt->execute(array(':key' => $key));
		$row = $stmt->fetch();
		return $row ? $row['value'] : $default;
	} catch (PDOException $e) {
		return $default;
	}
}

/**
 * Set a setting value in the database.
 */
function setSetting($key, $value)
{
	try {
		$db = getNelDatabase();
		$stmt = $db->prepare('INSERT INTO setting (setting, value) VALUES (:key, :val) ON DUPLICATE KEY UPDATE value = :val2');
		$stmt->execute(array(':key' => $key, ':val' => $value, ':val2' => $value));
	} catch (PDOException $e) {
		// Setting save failed silently; caller should handle via getSetting fallback
	}
}

/*
 * Permission rows that name no shard.
 *
 * A permission row gives an account access to a domain. When it names no
 * shard, ShardId is -1, the default of the column: that is what the setup,
 * the registration and the login script write. Earlier versions of the admin
 * page wrote 0 for the same thing, and an account can have both rows for one
 * domain. The functions below treat a 0 row as a -1 row everywhere, and the
 * admin page leaves exactly one row, with -1, whenever it touches one.
 *
 * Only -1 and 0 name all shards (nel_permission_is_all_shards). A row with a
 * ShardId below -1 names no shard and gives no access: the pages list it as
 * what it is, and it can only be removed.
 */

/**
 * The permission rows of an account for the pages that list them, in the
 * order the login script reads them. Where a domain has a 0 row beside its -1
 * row, the two are listed as the one row for all shards they amount to, with
 * what both hold; a 0 row on its own is listed as -1.
 */
function loadAccountPermissions($db, $uid)
{
	$stmt = $db->prepare('SELECT perm.DomainId, perm.ShardId, perm.AccessPrivilege, d.domain_name FROM permission perm LEFT JOIN domain d ON perm.DomainId = d.domain_id WHERE perm.UId = :uid ORDER BY perm.DomainId, perm.ShardId');
	$stmt->execute(array(':uid' => $uid));
	$perms = array();
	$domainsListed = array();
	foreach ($stmt->fetchAll() as $perm) {
		if (nel_permission_is_all_shards($perm['ShardId'])) {
			if (isset($domainsListed[$perm['DomainId']])) {
				$listed = $domainsListed[$perm['DomainId']];
				$perms[$listed]['AccessPrivilege'] = implode(',', nel_access_privilege_set($perms[$listed]['AccessPrivilege'] . ',' . $perm['AccessPrivilege']));
				continue;
			}
			$domainsListed[$perm['DomainId']] = count($perms);
			$perm['ShardId'] = -1;
		}
		$perms[] = $perm;
	}
	return $perms;
}

/**
 * Give an account the permission row of a domain that names no shard, or
 * change its access privilege. Afterwards the account has exactly one such
 * row for the domain, with ShardId -1: a 0 row on its own is turned into it,
 * a 0 row beside a -1 row is deleted. One transaction.
 */
function setDomainPermission($db, $uid, $domainId, $accessPriv)
{
	$key = array(':uid' => $uid, ':did' => $domainId);
	$db->beginTransaction();
	try {
		$stmt = $db->prepare('SELECT ShardId FROM permission WHERE UId = :uid AND DomainId = :did AND ShardId IN (-1, 0) FOR UPDATE');
		$stmt->execute($key);
		$found = array();
		foreach ($stmt->fetchAll() as $row) {
			$found[] = (int)$row['ShardId'];
		}
		if (in_array(-1, $found, true)) {
			$stmt = $db->prepare('DELETE FROM permission WHERE UId = :uid AND DomainId = :did AND ShardId = 0');
			$stmt->execute($key);
			$stmt = $db->prepare('UPDATE permission SET AccessPrivilege = :priv WHERE UId = :uid AND DomainId = :did AND ShardId = -1');
			$stmt->execute($key + array(':priv' => $accessPriv));
		} elseif (in_array(0, $found, true)) {
			$stmt = $db->prepare('UPDATE permission SET ShardId = -1, AccessPrivilege = :priv WHERE UId = :uid AND DomainId = :did AND ShardId = 0');
			$stmt->execute($key + array(':priv' => $accessPriv));
		} else {
			$stmt = $db->prepare('INSERT INTO permission (UId, DomainId, ShardId, AccessPrivilege) VALUES (:uid, :did, -1, :priv)');
			$stmt->execute($key + array(':priv' => $accessPriv));
		}
		$db->commit();
	} catch (PDOException $e) {
		$db->rollBack();
		throw $e;
	}
}

/**
 * Take away the permission row of a domain that names no shard: the -1 row,
 * and a 0 row if there is one.
 */
function removeDomainPermission($db, $uid, $domainId)
{
	$stmt = $db->prepare('DELETE FROM permission WHERE UId = :uid AND DomainId = :did AND ShardId IN (-1, 0)');
	$stmt->execute(array(':uid' => $uid, ':did' => $domainId));
}

/**
 * Check if the current session is impersonating another user.
 */
function isImpersonating()
{
	return !empty($_SESSION['impersonate_admin_uid']);
}

/**
 * Start impersonating a target user. Saves the admin's session and
 * switches identity to the target. Requires the admin to outrank the target.
 *
 * @param array $targetUser  Row from the `user` table (UId, Login, Email, Privilege)
 * @return bool  True if impersonation started
 */
function startImpersonation($targetUser)
{
	if (isImpersonating()) {
		return false; // Already impersonating
	}
	if (!canEditUser($targetUser['Privilege'])) {
		return false; // Can't impersonate equal or higher rank
	}
	// Save admin identity
	$_SESSION['impersonate_admin_uid'] = $_SESSION['account_uid'];
	$_SESSION['impersonate_admin_login'] = $_SESSION['account_login'];
	$_SESSION['impersonate_admin_privilege'] = $_SESSION['account_privilege'];
	// Switch to target user
	$_SESSION['account_uid'] = (int)$targetUser['UId'];
	$_SESSION['account_login'] = $targetUser['Login'];
	$_SESSION['account_email'] = $targetUser['Email'];
	$_SESSION['account_privilege'] = $targetUser['Privilege'];
	return true;
}

/**
 * Stop impersonating and restore the admin's session.
 *
 * @return bool  True if impersonation was stopped
 */
function stopImpersonation()
{
	if (!isImpersonating()) {
		return false;
	}
	$adminUid = (int)$_SESSION['impersonate_admin_uid'];
	// Restore admin identity from the database so a demotion that landed
	// while viewing-as is not undone by the cached privilege snapshot.
	try {
		$db = getNelDatabase();
		$stmt = $db->prepare('SELECT UId, Login, Email, Privilege FROM user WHERE UId = :uid');
		$stmt->execute(array(':uid' => $adminUid));
		$row = $stmt->fetch();
		if ($row) {
			$_SESSION['account_uid'] = (int)$row['UId'];
			$_SESSION['account_login'] = $row['Login'];
			$_SESSION['account_email'] = $row['Email'];
			$_SESSION['account_privilege'] = isset($row['Privilege']) ? $row['Privilege'] : '';
		} else {
			// Admin account gone — clear session entirely
			$_SESSION = array();
			return false;
		}
	} catch (PDOException $e) {
		// Fall back to the snapshot if the database is briefly unavailable
		$_SESSION['account_uid'] = $adminUid;
		$_SESSION['account_login'] = $_SESSION['impersonate_admin_login'];
		$_SESSION['account_privilege'] = $_SESSION['impersonate_admin_privilege'];
	}
	// Clear impersonation state
	unset($_SESSION['impersonate_admin_uid']);
	unset($_SESSION['impersonate_admin_login']);
	unset($_SESSION['impersonate_admin_privilege']);
	accountRegenerateSession();
	return true;
}

/**
 * Redirect to a page within the account tool.
 */
function redirect($page)
{
	header('Location: index.php?page=' . urlencode($page));
	exit;
}

/** The name the pages show: the setting account_site_name, else Ryzom Core */
function accountSiteName()
{
	$name = trim((string)getSetting('account_site_name', ''));
	return $name === '' ? 'Ryzom Core' : $name;
}

/**
 * The setting account_theme_css when it is a stylesheet of this web host: a
 * path from its root, without a host name and without a way up. Anything else
 * gives '', and the pages keep their own look.
 */
function accountThemeCss($value)
{
	$value = trim((string)$value);
	if (strlen($value) > 255 || strpos($value, '//') !== false || strpos($value, '..') !== false) {
		return '';
	}
	return preg_match('#^/[A-Za-z0-9._/-]+\.css$#D', $value) ? $value : '';
}

/**
 * The setting account_site_url when it is a path of this web host or an
 * https address. Anything else gives '', and the name is not a link.
 */
function accountSiteUrl($value)
{
	$value = trim((string)$value);
	if (strlen($value) > 255 || strpos($value, '..') !== false) {
		return '';
	}
	if (preg_match('#^/([A-Za-z0-9._~-][A-Za-z0-9._~/-]*)?$#D', $value)
		|| preg_match('#^https://[A-Za-z0-9.-]+(:[0-9]+)?(/[A-Za-z0-9._~/-]*)?$#D', $value)) {
		return $value;
	}
	return '';
}

/**
 * Escape HTML output.
 */
function h($str)
{
	// Nullable columns reach this (MOTD, GroupName, a permission with no
	// AccessPrivilege), and passing null is deprecated on php 8.1
	return htmlspecialchars((string)$str, ENT_QUOTES, 'UTF-8');
}

/**
 * Generate or retrieve a CSRF token for the current session.
 */
function csrfToken()
{
	if (empty($_SESSION['csrf_token'])) {
		$_SESSION['csrf_token'] = bin2hex(random_bytes(32));
	}
	return $_SESSION['csrf_token'];
}

/**
 * Return a hidden input field with the CSRF token.
 */
function csrfField()
{
	return '<input type="hidden" name="csrf_token" value="' . h(csrfToken()) . '">';
}

/**
 * Validate the CSRF token from the POST request.
 */
function csrfValidate()
{
	if (empty($_POST['csrf_token']) || empty($_SESSION['csrf_token'])
		|| !is_string($_POST['csrf_token']) || !is_string($_SESSION['csrf_token'])) {
		return false;
	}
	return hash_equals($_SESSION['csrf_token'], $_POST['csrf_token']);
}

/*
 * Invite links (tables invite and invite_extra, nel_00011.sql).
 *
 * An invite of an account counts while it can be used and once it is used,
 * and no longer when it is withdrawn or expired. An account has as many as the
 * setting invite_limit says, plus what the staff gave it in invite_extra. Only
 * the sha256 of the code is stored. The user table is MyISAM, so an invite is
 * taken with one conditional UPDATE before the account is made, and given back
 * when the account is refused.
 */

/** The invites of every account, 0 to 1000: the setting invite_limit */
function inviteLimitSetting()
{
	$v = getSetting('invite_limit', '0');
	return ctype_digit((string)$v) ? min((int)$v, 1000) : 0;
}

/** The days that a link stays open, 1 to 365: the setting invite_days */
function inviteDaysSetting()
{
	$v = getSetting('invite_days', '7');
	return (ctype_digit((string)$v) && (int)$v >= 1) ? min((int)$v, 365) : 7;
}

/** The invites of an account, with those that the staff gave it */
function inviteLimitFor($db, $uid)
{
	$stmt = $db->prepare('SELECT extra FROM invite_extra WHERE uid = :uid');
	$stmt->execute(array(':uid' => (int)$uid));
	$extra = $stmt->fetchColumn();
	return inviteLimitSetting() + ($extra === false ? 0 : (int)$extra);
}

/** How many of them are used or can still be used */
function inviteSlotsUsed($db, $uid)
{
	$stmt = $db->prepare('SELECT COUNT(*) FROM invite WHERE inviter_uid = :uid
		AND (used_by_uid IS NOT NULL OR (withdrawn_at IS NULL AND expires_at > :now))');
	$stmt->execute(array(':uid' => (int)$uid, ':now' => time()));
	return (int)$stmt->fetchColumn();
}

/** pending, used, expired or withdrawn */
function inviteStatus($row)
{
	if ($row['used_by_uid'] !== null) return 'used';
	if ($row['withdrawn_at'] !== null) return 'withdrawn';
	if ((int)$row['expires_at'] <= time()) return 'expired';
	return 'pending';
}

/**
 * Make an invite of the account. Returns its code, which exists only here, or
 * '' when the account has none left.
 */
function inviteCreate($db, $uid)
{
	$token = bin2hex(random_bytes(32));
	$now = time();
	$limit = inviteLimitFor($db, $uid);
	// one statement: the count and the insert cannot be split by a second request
	$stmt = $db->prepare('INSERT INTO invite (token_hash, inviter_uid, created_at, expires_at)
		SELECT :hash, :uid, :now, :exp FROM DUAL WHERE
		(SELECT COUNT(*) FROM invite WHERE inviter_uid = :uid2
			AND (used_by_uid IS NOT NULL OR (withdrawn_at IS NULL AND expires_at > :now2))) < :lim');
	$stmt->execute(array(':hash' => hash('sha256', $token), ':uid' => (int)$uid, ':now' => $now,
		':exp' => $now + inviteDaysSetting() * 86400, ':uid2' => (int)$uid, ':now2' => $now, ':lim' => $limit));
	if ($stmt->rowCount() !== 1) {
		return '';
	}
	return $token;
}

/**
 * The invite of a code while it can be used, else null. A link ends with the
 * account that made it.
 */
function inviteFind($db, $token)
{
	if (!is_string($token) || !preg_match('/^[0-9a-f]{64}$/', $token)) return null;
	$stmt = $db->prepare('SELECT i.* FROM invite i
		JOIN user u ON u.UId = i.inviter_uid WHERE i.token_hash = :hash');
	$stmt->execute(array(':hash' => hash('sha256', $token)));
	$row = $stmt->fetch();
	return ($row && inviteStatus($row) === 'pending') ? $row : null;
}

/** True when this request took the invite: one link, one account */
function inviteClaim($db, $id)
{
	$stmt = $db->prepare('UPDATE invite SET used_by_uid = 0, used_at = :now WHERE id = :id
		AND used_by_uid IS NULL AND withdrawn_at IS NULL AND expires_at > :now2');
	$stmt->execute(array(':now' => time(), ':id' => (int)$id, ':now2' => time()));
	return $stmt->rowCount() === 1;
}

/** Give back an invite whose account was not made */
function inviteRelease($db, $id)
{
	$stmt = $db->prepare('UPDATE invite SET used_by_uid = NULL, used_at = NULL WHERE id = :id AND used_by_uid = 0');
	$stmt->execute(array(':id' => (int)$id));
}

/** Note the account that was made with an invite */
function inviteFinish($db, $id, $uid)
{
	$stmt = $db->prepare('UPDATE invite SET used_by_uid = :uid WHERE id = :id AND used_by_uid = 0');
	$stmt->execute(array(':uid' => (int)$uid, ':id' => (int)$id));
}

/** Withdraw a pending invite; $inviterUid limits it to one account's own. */
function inviteWithdraw($db, $id, $inviterUid = null)
{
	$sql = 'UPDATE invite SET withdrawn_at = :now WHERE id = :id AND used_by_uid IS NULL AND withdrawn_at IS NULL AND expires_at > :now2';
	$args = array(':now' => time(), ':id' => (int)$id, ':now2' => time());
	if ($inviterUid !== null) {
		$sql .= ' AND inviter_uid = :uid';
		$args[':uid'] = (int)$inviterUid;
	}
	$stmt = $db->prepare($sql);
	$stmt->execute($args);
	return $stmt->rowCount() === 1;
}

/** The link to the registration page of this tool for a code */
function inviteLink($token)
{
	$host = isset($_SERVER['HTTP_HOST']) ? (string)$_SERVER['HTTP_HOST'] : '';
	if (!preg_match('/^[A-Za-z0-9.\-]+(:[0-9]+)?$/', $host)) {
		$host = isset($_SERVER['SERVER_NAME']) ? (string)$_SERVER['SERVER_NAME'] : 'localhost';
	}
	$dir = rtrim(str_replace('\\', '/', dirname(isset($_SERVER['SCRIPT_NAME']) ? $_SERVER['SCRIPT_NAME'] : '/account/index.php')), '/');
	return (accountRequestIsHttps() ? 'https://' : 'http://') . $host . $dir . '/index.php?page=register&invite=' . $token;
}

/* end of file */
