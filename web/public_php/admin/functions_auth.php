<?php

	/*
	 * THIS FILE SHOULD ONLY INCLUDE AUTHENTIFICATION RELATED FUNCTIONS
	 */

	function nt_auth_set_logging_count($user_id)
	{
		global $db;

		$sql = "UPDATE ". NELDB_USER_TABLE ." SET user_logged_count=user_logged_count+1,user_logged_last=". time() ." WHERE user_id=". (int)$user_id;
		$db->sql_query($sql);
	}

	function nt_auth_load_user($nelid)
	{
		global $db;

		$data = null;

		// same conditions as nt_auth_check_login(): deactivating a user or
		// its group ends the sessions it already has, not only new logins
		$sql = "SELECT * FROM ". NELDB_USER_TABLE ." LEFT JOIN ". NELDB_GROUP_TABLE ." ON (user_group_id=group_id) WHERE user_id=". (int)$nelid ." AND user_active=1 AND group_active=1";
		if ($result = $db->sql_query($sql))
		{
			if ($db->sql_numrows($result))
			{
				$data = $db->sql_fetchrow($result);
			}
		}

		return $data;
	}

	function nt_auth_get_group_name($group_id)
	{
		global $db;

		$sql = "SELECT user_name FROM ". NELDB_USER_TABLE ." WHERE user_id=". (int)$group_id;
		if ($result = $db->sql_query($sql))
		{
			if ($db->sql_numrows($result))
			{
				$row = $db->sql_fetchrow($result);
				return $row['user_name'];
			}
		}

		return null;
	}

	/*
	 * Turn a password into what goes in the user_password column. bcrypt is
	 * named explicitly rather than PASSWORD_DEFAULT so the result stays 60
	 * characters and keeps fitting the varchar(64) column.
	 */
	function nt_auth_hash_password($passwd)
	{
		return password_hash(trim($passwd), PASSWORD_BCRYPT);
	}

	/*
	 * Check a password against a stored value. Accounts created before the
	 * move to bcrypt still hold a plain md5 of the password; those are
	 * accepted, and the caller rehashes them.
	 */
	function nt_auth_verify_password($passwd, $stored)
	{
		$passwd = trim($passwd);
		$stored = (string)$stored;

		if ($stored === '') return false;

		if (strlen($stored) === 32 && ctype_xdigit($stored))
		{
			// legacy md5, compared without leaking where it stops matching
			return hash_equals($stored, md5($passwd));
		}

		return password_verify($passwd, $stored);
	}

	/*
	 * True when the stored value is one of the old md5 hashes and should be
	 * replaced the next time we see the password in clear.
	 */
	function nt_auth_password_needs_rehash($stored)
	{
		$stored = (string)$stored;

		if (strlen($stored) === 32 && ctype_xdigit($stored)) return true;

		return password_needs_rehash($stored, PASSWORD_BCRYPT);
	}

	function nt_auth_check_login($user, $passwd)
	{
		global $db, $tpl;

		$data = null;

		$user = $db->sql_escape_string(trim($user));

		// look the account up by name and check the password in php: the
		// stored value is a hash we cannot reproduce inside the query
		$sql = "SELECT * FROM ". NELDB_USER_TABLE ." LEFT JOIN ". NELDB_GROUP_TABLE ." ON (user_group_id=group_id) WHERE user_name='". $user ."' AND user_active=1 AND group_active=1";
		$row = null;
		if ($result = $db->sql_query($sql))
		{
			if ($db->sql_numrows($result))
			{
				$row = $db->sql_fetchrow($result);
			}
		}

		// Failed logins are counted in the NeL database, like those of the
		// game, the account tool and the setup (tools/login_throttle.php):
		// by account and by address, however many sessions are used. An
		// unknown name counts by address only. A refused attempt is not a
		// guess and checks no password.
		$throttle_db		= null;
		$throttle_account	= $row ? 'tool:'. intval($row['user_id']) : '';
		try
		{
			$throttle_db = nt_auth_throttle_db();
			if ($throttle_db)
			{
				list($throttle_id, $throttle_refused) = loginThrottleBegin($throttle_db, $throttle_account);
				if ($throttle_refused)
				{
					loginThrottleForget($throttle_db, $throttle_id);
					$tpl->assign('tool_login_error', 'Too many failed logins: wait a few minutes and try again.');
					return null;
				}
			}
		}
		catch (Throwable $e)
		{
			// before the setup upgrade that creates login_failure the site
			// answers maintenance anyway; nothing is refused meanwhile. Not
			// only PDOException: an error of the database extension throws
			// Error, which would end every admin login.
			error_log('admin tool login: the login throttle of the NeL database is not available: '. $e->getMessage());
			$throttle_db = null;
		}

		if (!$row)
		{
			nt_auth_dummy_password_verify($passwd);
		}
		elseif (nt_auth_verify_password($passwd, $row['user_password']))
		{
			if (nt_auth_password_needs_rehash($row['user_password']))
			{
				$sql = "UPDATE ". NELDB_USER_TABLE ." SET user_password='". $db->sql_escape_string(nt_auth_hash_password($passwd)) ."' WHERE user_id=". intval($row['user_id']);
				$db->sql_query($sql);
			}
			$data = $row;
		}

		if ($data && $throttle_db)
		{
			try
			{
				loginThrottleClear($throttle_db, $throttle_account);
			}
			catch (Throwable $e)
			{
				error_log('admin tool login: login throttle clear failed: '. $e->getMessage());
			}
		}

		if (!$data)
			$tpl->assign('tool_login_error', 'Wrong login or password.');

		return $data;
	}

	/*
	 * The NeL database ($cfg['db']['shard']) that holds the login throttle
	 * table, with the throttle functions loaded. Null, logged, when php has
	 * no PDO or the web configuration names no NeL database; a failing
	 * connection throws for the caller to log. The connect timeout is the
	 * one of getDatabase(), which other pages share and which sets none.
	 */
	function nt_auth_throttle_db()
	{
		global $cfg;

		if (!class_exists('PDO'))
		{
			error_log('admin tool login: php has no PDO extension, failed logins are not counted');
			return null;
		}

		if (!isset($cfg['db']['shard']['host'], $cfg['db']['shard']['port'], $cfg['db']['shard']['user'], $cfg['db']['shard']['pass'], $cfg['db']['shard']['name']))
		{
			error_log('admin tool login: no NeL database in the web configuration ($cfg[\'db\'][\'shard\']), failed logins are not counted');
			return null;
		}

		require_once(dirname(dirname(__FILE__)) .'/tools/account_common.php');
		require_once(dirname(dirname(__FILE__)) .'/tools/login_throttle.php');

		return getDatabase($cfg['db']['shard']['host'], $cfg['db']['shard']['port'], $cfg['db']['shard']['user'], $cfg['db']['shard']['pass'], $cfg['db']['shard']['name']);
	}

	/*
	 * A name that is unknown or not active used to answer before any bcrypt
	 * work was done, and the quicker answer told which names are real. This
	 * costs what checking a real account costs: a fixed hash of a random
	 * string nobody kept, at the cost password_hash() uses on this php, which
	 * is what nt_auth_hash_password() stores and what a login rehashes to.
	 */
	function nt_auth_dummy_password_verify($passwd)
	{
		$hash = sprintf('$2y$%02d$', PASSWORD_BCRYPT_DEFAULT_COST) .'06Yn3CaQozuhs6Wj5mzxZuJ7ShSTn6bYFfXm29M3iXbSX4Dr4bLx6';
		password_verify(trim($passwd), $hash);
	}

	function nt_auth_load_login()
	{
		global $tpl;

		$tpl->assign('tool_login_title', 'Login');
		$tpl->display('index_login.tpl');
	}

	function nt_auth_start_session()
	{
		global $NEL_SETUP_SESSION;
		if (isset($NEL_SETUP_SESSION) && ($NEL_SETUP_SESSION))
		{
			return;
		}

		// Without httponly the session id is readable by any script that
		// makes it onto a page; without a samesite policy the cookie rides
		// along on cross site form posts. Only ask for the secure flag when
		// the request itself arrived over tls, or a plain http install could
		// never log in.
		ini_set('session.cookie_httponly', '1');
		ini_set('session.use_only_cookies', '1');
		ini_set('session.cookie_samesite', 'Lax');
		// a session id that this server did not hand out is replaced, so
		// nobody can pick the id of a session that someone else signs in with
		ini_set('session.use_strict_mode', '1');
		if ((isset($_SERVER['HTTPS']) && $_SERVER['HTTPS'] !== '' && strtolower($_SERVER['HTTPS']) !== 'off')
			|| (isset($_SERVER['SERVER_PORT']) && $_SERVER['SERVER_PORT'] == 443))
		{
			ini_set('session.cookie_secure', '1');
		}

		session_name(NELTOOL_SESSIONID);
		session_cache_limiter('nocache');
		session_start();

		// pages of another site cannot show these in a frame and have them
		// clicked, and a browser takes an answer for the type it is sent as
		header('X-Frame-Options: SAMEORIGIN');
		header("Content-Security-Policy: frame-ancestors 'self'");
		header('X-Content-Type-Options: nosniff');
		// the address of a page here can hold the form token and the names of
		// shards, guilds and characters: no request it makes names the page
		// (nothing in the web pages reads the Referer)
		header('Referrer-Policy: no-referrer');

		header("Expires: Mon, 01 May 2000 06:00:00 GMT");
		header("Last-Modified: ". gmdate("D, d M Y H:i:s") ." GMT");
		header("Cache-Control: no-store, no-cache, must-revalidate");
		header("Cache-Control: post-check=0, pre-check=0", false);
		header("Pragma: no-cache");
	}

	function nt_auth_stop_session()
	{
		global $NEL_SETUP_SESSION;
		if (isset($NEL_SETUP_SESSION) && ($NEL_SETUP_SESSION))
		{
			return;
		}

		global $NELTOOL;

		foreach($NELTOOL['SESSION_VARS'] as $key => $val)
		{
			unset($NELTOOL['SESSION_VARS'][$key]);
		}
	}

	function nt_auth_set_session_var($name, $value)
	{
		global $NELTOOL;

		$NELTOOL['SESSION_VARS'][$name] = $value;
	}

	function nt_auth_get_session_var($name)
	{
		global $NELTOOL;

		if (isset($NELTOOL['SESSION_VARS'][$name])) return $NELTOOL['SESSION_VARS'][$name];
		return null;
	}

	function nt_auth_unset_session_var($name)
	{
		global $NELTOOL;

		unset($NELTOOL['SESSION_VARS'][$name]);
	}

	/*
	 * Per-session CSRF token for state-changing links and forms. Grade
	 * changes still go over GET (templates build the hrefs that way), so
	 * SameSite=Lax alone does not stop a top-level forged link.
	 */
	function nt_csrf_token()
	{
		$token = nt_auth_get_session_var('nel_csrf');
		if (!is_string($token) || $token === '')
		{
			try {
				$token = bin2hex(random_bytes(16));
			} catch (Exception $e) {
				$token = bin2hex(openssl_random_pseudo_bytes(16));
			}
			nt_auth_set_session_var('nel_csrf', $token);
		}
		return $token;
	}

	function nt_csrf_check($token)
	{
		$expected = nt_auth_get_session_var('nel_csrf');
		return is_string($expected) && $expected !== ''
			&& is_string($token) && hash_equals($expected, $token);
	}

?>
