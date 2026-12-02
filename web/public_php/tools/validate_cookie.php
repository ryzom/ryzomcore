<?php
	// _once: login/config.php defines a function now, and every ring page
	// reaches this file after something else already loaded that config
	include_once('../login/config.php');

	// the Ring pages answer the in-game browser: a PHP message names files of the server
	ini_set('display_errors', '0');

	function convertCookieForActionHandler($cookie)
	{
		$ret = "";
		for ($i = 0; $i<strlen($cookie); ++$i)
		{
			if ($cookie[$i] == '|')
				$ret .= '_';
			else
				$ret .= $cookie[$i];
		}
		return $ret;
	}

	function validateCookie(&$userId, &$domainId, &$charId)
	{
		global $DBHost, $DBPort, $RingDBUserName, $RingDBPassword, $RingDBName, $AcceptUnknownUser;

		// Most callers do not know the domain yet and pass -1: the cookie row
		// itself carries it (current_domain_id). The domain table has no row
		// for -1 (domain_id is unsigned), so asking getDomainInfo() first
		// killed the request before the cookie was even looked at. Only ask
		// the domain table when the caller supplies a real id; otherwise the
		// configured ring database is where the cookies of this web host live.
		if (intval($domainId) >= 0)
		{
			$domainInfo = getDomainInfo($domainId);
			$ringDBName = $domainInfo['ring_db_name'];
		}
		else
		{
			$ringDBName = $RingDBName;
		}

		// Distinct failure strings map cookie/status state for an attacker.
		// Say the same thing to the client; keep detail for the server log only.
		$authFailed = function ($detail) {
			error_log('validateCookie: ' . $detail);
			echo "Authentication failed<BR>";
			return false;
		};

		if (!isset($_COOKIE["ryzomId"]))
		{
			return $authFailed('cookie missing');
		}
		
		// The first cookie field is CInetAddress::hash32() of the address
		// the login request came from (see CLoginService::on_login). It is
		// not compared with the address of this request: a player whose
		// login and web requests leave from different addresses (IPv6 and
		// IPv4, a web host on IPv4 only, an address pool) is the same
		// player. The cookie is this user's credential: never print it.
		$cookie = $_COOKIE["ryzomId"];
		if (!is_string($cookie) || !preg_match('/^[0-9A-Fa-f]{8}\|/', $cookie))
		{
			return $authFailed('cookie malformed');
		}

		// check the cookie in the database		
		$link = mysqli_connect($DBHost, $RingDBUserName, $RingDBPassword, NULL, $DBPort) or die ("Can't connect to database");
		if (function_exists('nel_mysqli_set_charset'))
			nel_mysqli_set_charset($link);
		mysqli_select_db($link, $ringDBName) or die ("Can't access to the table");

		$cookie = mysqli_real_escape_string($link, $cookie);
		$query = "SELECT user_id, current_status, current_domain_id FROM ring_users where cookie='$cookie'";
		$result = mysqli_query($link, $query) or die ("Can't execute the query");

		if (mysqli_num_rows($result) == 0)
		{
			return $authFailed('cookie not in database');
		}
		
		$row = mysqli_fetch_assoc($result);
		
		if ($row["current_status"] != "cs_logged" && $row["current_status"] != "cs_online" )
		{
			return $authFailed('user status '.$row["current_status"].' for user '.$row["user_id"]);
		}
		
		$userId = $row["user_id"];
		$domainId = $row["current_domain_id"];
		$charId = (intval($userId) << 4) | getCharSlot();

		// the pages carry the player's sessions, the token of the forms and,
		// in their Lua, the login cookie
		if (!headers_sent())
			header('Cache-Control: no-store');

		return true;
	}

	// The character id is userId<<4 | charSlot, so the slot is a four bit
	// field: in game it is 0..14, and 15 means "out of game, any character".
	// The slot arrives with the request, so it has to be masked here -- a
	// larger value carries into the user id part of the character id and
	// addresses another account's characters.
	function getCharSlot()
	{
		if (isset($_GET["charSlot"]))
			$slot = intval($_GET["charSlot"]);
		else if (isset($_POST["charSlot"]))
			$slot = intval($_POST["charSlot"]);
		else
			$slot = 0; // temp dev: use 0 as the "ring character"

		return $slot & 0xf;
	}

	// The secret of the Ring form tokens, kept in the setting table of the NeL
	// database and made the first time it is needed (the account tool's Dev
	// page shows only the settings it manages). '' when it cannot be had,
	// which refuses every Ring action.
	function ringFormSecret()
	{
		static $secret = null;
		if ($secret !== null)
			return $secret;
		$secret = '';
		global $DBHost, $DBPort, $DBUserName, $DBPassword, $DBName;
		$link = @mysqli_connect($DBHost, $DBUserName, $DBPassword, $DBName, $DBPort);
		if (!$link)
		{
			error_log('ringFormSecret: cannot connect to the NeL database');
			return $secret;
		}
		$query = "SELECT value FROM setting WHERE setting = 'ring_form_secret'";
		$result = @mysqli_query($link, $query);
		$row = $result ? mysqli_fetch_row($result) : null;
		if (!$row)
		{
			$fresh = bin2hex(random_bytes(32));
			// two first requests at once: the one that inserts first wins, and
			// both read its value back
			@mysqli_query($link, "INSERT IGNORE INTO setting (setting, value) VALUES ('ring_form_secret', '".mysqli_real_escape_string($link, $fresh)."')");
			$result = @mysqli_query($link, $query);
			$row = $result ? mysqli_fetch_row($result) : null;
		}
		if ($row && strlen($row[0]) >= 32)
			$secret = $row[0];
		else if ($row)
			error_log('ringFormSecret: the ring_form_secret setting of the NeL database is shorter than 32 characters; delete its row and the Ring pages make a new one');
		else
			error_log('ringFormSecret: the setting table of the NeL database has no ring_form_secret and none could be written');
		mysqli_close($link);
		return $secret;
	}

	// The Ring pages act for the character of the login cookie, and the
	// in-game browser sends that cookie with every request to this host,
	// also with a form or a page refresh that a page of another site makes it
	// send. Each form of these pages therefore carries this token, which such
	// a page cannot read. It is made with a secret of the server, so it cannot
	// be computed from the cookie alone. The cookie itself is a bearer
	// credential of the session: it is not bound to an address, and whoever
	// holds it acts as the player until the player logs out.
	function ringFormToken()
	{
		if (!isset($_COOKIE['ryzomId']) || !is_string($_COOKIE['ryzomId']))
			return '';
		$secret = ringFormSecret();
		if ($secret === '')
			return '';
		return hash_hmac('sha256', 'ring-form|'.getCharSlot().'|'.$_COOKIE['ryzomId'], $secret);
	}

	function ringFormTokenField()
	{
		return "<input type='hidden' name='ringToken' value='".ringFormToken()."'>";
	}

	// Call after validateCookie() in every page that acts: anything else than
	// a post from a form of these pages stops here.
	function requireRingFormPost()
	{
		if (ringFormSecret() === '')
		{
			echo "The Ring pages cannot check their forms on this server: they could not read or make the ring_form_secret setting (at least 32 characters) in the NeL database. The database user of the web pages needs INSERT on the setting table once; the server log says what failed. Nothing was done.<br>";
			echo '<a href="'.ringStartPage().'">Return to main</a>';
			die();
		}
		$token = ringFormToken();
		if ($_SERVER['REQUEST_METHOD'] !== 'POST' || $token === ''
			|| !isset($_POST['ringToken']) || !is_string($_POST['ringToken'])
			|| !hash_equals($token, $_POST['ringToken']))
		{
			echo "This request did not come from a form of the Ring pages. Nothing was done.<br>";
			echo '<a href="'.ringStartPage().'">Return to main</a>';
			die();
		}
	}

	// The address of the Ring start page for the character slot of this
	// request. The start page shows the sessions and the invitations of one
	// character: a link to it without the slot shows those of slot 0, which
	// is another character or none.
	function ringStartPage()
	{
		return 'web_start.php?charSlot='.getCharSlot();
	}

	/*
	 * Front-end service addresses from the session manager land in the
	 * client action-handler string and the login "1#..." protocol line.
	 * Only host:port (or bare host) forms that cannot reframe those payloads.
	 */
	function validShardAddr($addr)
	{
		if (!is_string($addr) || $addr === '')
			return false;
		// IPv4 / hostname / limited IPv6-ish, optional :port; no spaces,
		// quotes, pipes, hashes or control characters.
		// \z: a '$' would also take the address with a newline after it
		return (bool)preg_match('/^[A-Za-z0-9._:-]{1,128}\z/', $addr)
			&& strpos($addr, '|') === false
			&& strpos($addr, '#') === false
			&& strpos($addr, '"') === false
			&& strpos($addr, "'") === false;
	}

