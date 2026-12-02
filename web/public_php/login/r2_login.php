<?php

	error_reporting(E_ERROR | E_PARSE);
	set_error_handler('err_callback');

	// The answers here are the "1:..." / "0:..." lines the client parses, but
	// several of them quote the login back ("Invalid account: %1"), and with
	// the default html content type a browser renders that. Say what this is
	// and stop the browser from guessing otherwise.
	header('Content-Type: text/plain; charset=utf-8');
	header('X-Content-Type-Options: nosniff');
	// the answer holds the login cookie
	header('Cache-Control: no-store');

	// For error handling, buffer all output
	ob_start('ob_callback_r2login');

	include_once('config.php');
	include_once('login_translations.php');
	include_once('../tools/nel_message.php');
	include_once('../tools/domain_info.php');
	include_once('../tools/shard_access.php');
	include_once('../tools/account_common.php'); // the password length rule of the account tool
	include_once('../tools/login_throttle.php');
	include_once('login_service_itf.php');
	include_once('../ring/join_shard.php');


    function get_salt($password)
    {
        // Rows with no password reach this too (the column is nullable).
        // Indexing an empty string is an error on php 8, and handing the
        // client an empty salt tells it which accounts have no password;
        // answer with a fixed one instead, exactly as an unknown login is
        // answered, and let the comparison refuse the login.
        $password = (string)$password;
        if (strlen($password) < 2)
        {
            return 'AA';
        }
        if ($password[0] == '$')
        {
            $salt = substr($password, 0, 19);
        }
        else
        {
            $salt = substr($password, 0, 2);
        }
        return $salt;
    }

	// see errorMsg
	function errorMsgBlock($errNum=GENERIC_ERROR_NUM) // $mixedArgs
	{
		$args = func_get_args();
		return '0:'.call_user_func_array('errorMsg', $args);
	}

	class LoginCb extends CLoginServiceWeb
	{
		// receive the login result sent back by the LS
		function loginResult($userId, $cookie, $resultCode, $errorString)
		{
			global $RingWebHost, $RingWebHostPHP;
			global $domainId;

			if ($resultCode == 0 && $cookie != "")
			{
				// gather the domain information (server version, patch urls and backup patch url
				global $DBHost, $DBPort, $DBUserName, $DBPassword, $DBName, $AutoInsertInRing;

				$link = mysqli_connect($DBHost, $DBUserName, $DBPassword, NULL, $DBPort) or die (errorMsgBlock(3004, 'main', $DBHost, $DBUserName));
				nel_mysqli_set_charset($link);
				mysqli_select_db ($link, $DBName) or die (errorMsgBlock(3005, 'main', $DBName, $DBHost, $DBUserName));
				$domainId = intval($domainId);
			$query = "SELECT * FROM domain WHERE domain_id=$domainId";
				$result = mysqli_query ($link, $query) or die (errorMsgBlock(3006, $query, 'main', $DBName, $DBHost, $DBUserName, mysqli_error($link)));

				if( mysqli_num_rows($result) != 1)
				{
					die(errorMsgBlock(3001, $domainId));
				}
				$row = mysqli_fetch_array($result);

				// Session token for ring/webig. Same flags as the admin
				// session cookie: httponly so page script cannot lift it,
				// samesite=Lax so it does not ride on cross-site posts.
				// Secure only when this request itself arrived over tls.
				$cookie_opts = array(
					'expires' => 0,
					'path' => '/',
					'httponly' => true,
					'samesite' => 'Lax',
				);
				if ((isset($_SERVER['HTTPS']) && $_SERVER['HTTPS'] !== '' && strtolower($_SERVER['HTTPS']) !== 'off')
					|| (isset($_SERVER['SERVER_PORT']) && (int)$_SERVER['SERVER_PORT'] === 443))
				{
					$cookie_opts['secure'] = true;
				}
				setcookie('ryzomId', $cookie, $cookie_opts);
				$_COOKIE["ryzomId"] = $cookie; // make it available immediately

				// Auto-join an available mainland shard
				global $FSHostLuaMode, $FSHostResultStr;
				$FSHostLuaMode = false;
				$res = joinMainland($userId, $domainId, $row["domain_name"]);

				if ($res)
				{
					// return the cookie to the user, il will then be used as an auth to browse the site and to connect to the shard
					//echo "1#".$cookie."#http://".$RingWebHost."/ring/web_start.php\n";
// use this line to use woopra stats
//                  echo "1#".$cookie."#".$FSHostResultStr."#http://".$RingWebHost."/ring/web_start.php#http://".$RingWebHostPHP."/ring/#1\n";
					// the Ring pages over the scheme of this login, whose cookie
					// is marked secure when it came over tls; the client trusts
					// web pages over tls only (WebIgTrustedHttpsOnly, on by
					// default)
					$ringScheme = !empty($cookie_opts['secure']) ? 'https' : 'http';
					echo "1#".$cookie."#".$FSHostResultStr."#".$ringScheme."://".$RingWebHost."/ring/web_start.php#".$ringScheme."://".$RingWebHostPHP."/ring/\n";
					// return the ring domain information
					echo $row["patch_version"]."#".$row["backup_patch_url"]."#".$row["patch_urls"];
				}
				else
				{
					global $JoinSessionResultCode, $JoinSessionResultMsg;
					// the result globals are only set when the session manager
					// answered; a timeout inside joinMainland leaves them unset
					// and 4000+null used to render as a bare generic error
					if (!isset($JoinSessionResultCode))
						echo errorMsgBlock(3003);
					else
						echo errorMsgBlock(BASE_TRANSLATED_RSM_ERROR_NUM + $JoinSessionResultCode, $JoinSessionResultCode, $JoinSessionResultMsg, $userId);
				}
			}
			else
			{
				// empty cookie, this mean the user id can't be validated by the LS
				echo errorMsgBlock(BASE_TRANSLATED_LS_ERROR_NUM + $resultCode, $resultCode, $errorString, $userId);
			}
		}
	}

	// Runs a clean up of the login throttle (tools/login_throttle.php); a
	// database error there is logged, and the login answers as it would.
	function throttleQuietly($function, $db, $arg)
	{
		try
		{
			$function($db, $arg);
		}
		catch (PDOException $e)
		{
			$logFile = new CWwwLog();
			$logFile->logStr('login throttle: '.$function.' failed: '.$e->getMessage());
		}
	}

	class CWwwLog
	{
		//function CWwwLog() {}

		/*
		 * Return the log directory. Create it if it does not exist, or return false if creation failed.
		 */
		function getSafeLogDir()
		{
			// Examples:
			// __FILE__ = r:\code\ryzom\www\login\config.php
			// $_SERVER['PATH_TRANSLATED'] = 'r:/code/ryzom/www/login//r2_login.php'
			// $_SERVER['SCRIPT_FILENAME'] = 'r:/code/ryzom/www/login//r2_login.php'
			global $LogRelativePath;
			// without the path (config.php not read yet) the log would land
			// next to this script, in the web root: write nothing then
			if (!isset($LogRelativePath) || $LogRelativePath === '')
				return false;
			$pathInfo = pathinfo(__FILE__);
			$logPath = $pathInfo['dirname'].'/'.$LogRelativePath;
			if (!is_dir($logPath))
			{
				$res = mkdir($logPath, 0700);
				return $res ? $logPath : false;
			}
			return $logPath;
		}

		function logStr($str)
		{
			$logPath = $this->getSafeLogDir();
			if ($logPath !== false)
			{
				// The client still sends the password on the query string
				// (cmd=login). Never write that URI into the log — scrub the
				// password field and only record cmd/login for context.
				$uri = isset($_SERVER['REQUEST_URI']) ? (string)$_SERVER['REQUEST_URI'] : '';
				$uri = preg_replace('/([?&]password=)[^&]*/i', '$1***', $uri);
				$fp = fopen($logPath.'/r2_login_'.date('Y-m-d').'.log', 'a');
				fwrite($fp, date('Y-m-d H:i:s').' ('.$_SERVER['REMOTE_ADDR'].':'.$uri."): $str\n");
				fclose($fp);
			}
		}
	}

	// Callback called on end of output buffering
	function ob_callback_r2login($buffer)
	{
		// Log only in case of error or malformed result string.
		// Success is '1:' for cmd=ask and '1#' for cmd=login; the login
		// answer carries the session cookie, which must stay out of the log.
		$blockHd = substr($buffer, 0, 2);
		if ($blockHd != '1:' && $blockHd != '1#')
		{
			$logFile = new CWwwLog();
			$logFile->logStr(str_replace("\n",'\n',$buffer));
		}
		return $buffer; // sent to output
	}

	// Callback called on error. $vars must stay optional: php 8 calls the
	// handler with four arguments, and a handler that demands five turns
	// every warning (a refused login-service socket, say) into a fatal.
	function err_callback($errno, $errmsg, $filename, $linenum, $vars = null)
	{
		$logFile = new CWwwLog();
		$logFile->logStr("PHP ERROR/$errno $errmsg ($filename:$linenum)");
		// IGNORE_ARGS, or the frame for checkUserValidity() writes the
		// submitted password into the log -- the very thing logStr() scrubs
		// out of the request uri. Any php notice raised during a login was
		// enough to spill it.
		$logFile->logStr("PHP CALLSTACK/" . print_r(debug_backtrace(DEBUG_BACKTRACE_IGNORE_ARGS), TRUE));
		// Never die after an error
	}

	if (!isset($_GET['cmd']))
	{
		die (errorMsgBlock(3002));
	}

	// check for 'clear password' tag
	if (!isset($_GET['cp']))
	{
		$cp = 0;
	}
	else
	{
		$cp = $_GET['cp'];
	}

	$submittedLang = isset($_GET['lg']) ? $_GET['lg'] : 'unknown';
	// The debug variant of the messages carries the database host, the
	// database user, the failing query and the mysql error text. This
	// endpoint is reachable by anyone, so the client does not get to ask
	// for it: $LoginAllowDbg has to be turned on in the site config.
	// Exception: once the password check passes for an account whose
	// privilege contains :DEV:, checkUserValidity turns $DisplayDbg on
	// for the rest of the request (permission, LS and join errors).
	global $LoginAllowDbg;
	$DisplayDbg = (isset($LoginAllowDbg) && $LoginAllowDbg)
		&& isset($_GET['dbg']) && ($_GET['dbg'] == 1);

	// The three login fields are only ever read from here. A request that
	// leaves one out used to reach mysqli_real_escape_string() and crypt()
	// as null -- a deprecation on php 8.1 for every one of them, and one
	// line per warning in the login log through err_callback().
	$reqLogin		= isset($_GET['login']) && is_string($_GET['login']) ? $_GET['login'] : '';
	$reqPassword	= isset($_GET['password']) && is_string($_GET['password']) ? $_GET['password'] : '';
	$reqClientApp	= isset($_GET['clientApplication']) && is_string($_GET['clientApplication']) ? $_GET['clientApplication'] : '';

	switch($_GET['cmd'])
	{
	case 'ask':
		// client ask for a login salt
		askSalt($reqLogin, $submittedLang);
		die();
	case 'login':
		$domainId = -1;
		// Password guessing is limited by account and by address, in the NeL
		// database, so a guesser gains nothing from new connections or
		// sessions (tools/login_throttle.php). The attempt is written first
		// and stays when the name or the password is refused.
		try
		{
			$throttleDb = getDatabase($DBHost, $DBPort, $DBUserName, $DBPassword, $DBName);
			$throttleAccount = loginThrottleAccount($throttleDb, $reqLogin);
			list($throttleId, $throttled) = loginThrottleBegin($throttleDb, $throttleAccount);
		}
		catch (PDOException $e)
		{
			die(errorMsgBlock(3004, 'main', $DBHost, $DBUserName));
		}
		if ($throttled)
		{
			// not a guess: the password was not looked at
			throttleQuietly('loginThrottleForget', $throttleDb, $throttleId);
			setMsgLanguage($submittedLang);
			echo '0:'.errorMsg(2005);
			break;
		}
		// client sent is login info
		$LoginCredentialRefused = false;
		if (!checkUserValidity($reqLogin, $reqPassword, $reqClientApp, $cp, $id, $reason, $priv, $extended, $domainId, $submittedLang))
		{
			// the attempt counts when the name or the password was refused,
			// not for the refusals that come after the password was right
			// (closed domain and such)
			if (!$LoginCredentialRefused)
				throttleQuietly('loginThrottleForget', $throttleDb, $throttleId);
			echo '0:'.$reason;
		}
		else
		{
			throttleQuietly('loginThrottleClear', $throttleDb, $throttleAccount);

			// retreive the domain info
			$domainInfo = getDomainInfo($domainId);

			// if we need to create missing ring info
			if ($AutoCreateRingInfo)
			{
				// check if the ring user exist, and create it if not
				$ringDb = mysqli_connect($DBHost, $RingDBUserName, $RingDBPassword, NULL, $DBPort) or die(errorMsgBlock(3004, 'Ring', $DBHost, $RingDBUserName));
				nel_mysqli_set_charset($ringDb);
				mysqli_select_db ($ringDb, $domainInfo['ring_db_name']) or die(errorMsgBlock(3005, 'Ring', $domainInfo['ring_db_name'], $DBHost, $RingDBUserName));
				$query = "SELECT user_id FROM ring_users where user_id = '".$id."'";
				$result = mysqli_query ($ringDb, $query) or die(errorMsgBlock(3006, $query, 'Ring', $domainInfo['ring_db_name'], $DBHost, $RingDBUserName, mysqli_error($ringDb)));

				if (mysqli_num_rows($result) == 0)
				{
					// no ring user record, build one
					$login = mysqli_real_escape_string($ringDb, $_GET['login']);
					$query = "INSERT INTO ring_users SET user_id = '$id', user_name = '$login', user_type='ut_pioneer'";
					$result = mysqli_query ($ringDb, $query) or die(errorMsgBlock(3006, $query, 'Ring', $domainInfo['ring_db_name'], $DBHost, $RingDBUserName, mysqli_error($ringDb)));
				}
			}

//			// check domain status
//			if ($domainInfo['status'] == "ds_close")
//			{
//				// the domain is closed
//				echo "0:Server is currently closed";
//				die;
//			}
//			else if ($domainInfo['status'] == "ds_dev" && strstr($priv, ":DEV:") == false)
//			{
//				// the domain is open to dev only
//				echo "0:You are not allowed to connect now, retry later";
//				die;
//			}
//			else if ($domainInfo['status'] == "ds_restricted")
//			{
//				// check for one of the needed privilege
//				if (	strstr($priv, ":DEV:") == false
//					&& 	strstr($priv, ":SGM:") == false
//					&& 	strstr($priv, ":GM:") == false
//					&& 	strstr($priv, ":EG:") == false)
//				{
//					// the domain is open to privileged user only
//					echo "0:You are not allowed to connect now, retry later";
//					die;
//				}
//			}

			// store the web host for this domain
			global $RingWebHost, $RingWebHostPHP;
			$RingWebHost = $domainInfo['web_host'];
			$RingWebHostPHP = $domainInfo['web_host_php'];

			$LSaddr = explode(":", $domainInfo['login_address']);

			// ask for a session cookie to the login service
			$login = new LoginCb;
			$res = "";
			$login->connect($LSaddr[0], $LSaddr[1], $res);
//			$lsProxy = new CLoginServiceWebProxy;
			$login->login($id, $_SERVER["REMOTE_ADDR"], $domainId);

			// wait for the return message
//			$lsSkel = new CLoginServiceWebSkel;
			if (!$login->waitCallback())
			{
				die(errorMsgBlock(3003));
			}

			//the rest of the process is done in the callback function
		}
	}

	// no more to do (other global statement are old garbage)
	die();

// ----------------------------------------------------------------------------------------
// Functions
// ----------------------------------------------------------------------------------------

	// $reason contains the reason why the check failed or success
	// return true if the check is ok
	function checkUserValidity ($login, $password, $clientApplication, $cp, &$id, &$reason, &$priv, &$extended, &$domainId, $lang)
	{
		global $DBHost, $DBPort, $DBUserName, $DBPassword, $DBName, $AcceptUnknownUser;

		setMsgLanguage($lang);

		$link = mysqli_connect($DBHost, $DBUserName, $DBPassword, NULL, $DBPort) or die (errorMsgBlock(3004, 'main', $DBHost, $DBUserName));
		nel_mysqli_set_charset($link);
		mysqli_select_db ($link, $DBName) or die (errorMsgBlock(3005, 'main', $DBName, $DBHost, $DBUserName));

		// we map the client application to the domain name
		$domainName = mysqli_real_escape_string($link, $clientApplication);

		// retreive the domain id
		$query = "SELECT domain_id FROM domain WHERE domain_name='$domainName'";
		$result = mysqli_query ($link, $query) or die (errorMsgBlock(3006, $query, 'main', $DBName, $DBHost, $DBUserName, mysqli_error($link)));

		if (mysqli_num_rows($result) == 0)
		{
			// unrecoverable error, we must giveup
			$reason = errorMsg(3007, $domainName);
			mysqli_close($link);
			return false;
		}

		$row = mysqli_fetch_array($result);
		$domainId = $row[0];

		// retreive the domain info
		$domainInfo = getDomainInfo($domainId);

		// the access privilege the domain status asks for, a member of the
		// SET permission.AccessPrivilege. ds_close asks for none of them: a
		// closed domain admits nobody, and the paths that write a permission
		// row below must never try to store CLOSE.
		$accessPriv = nel_access_privilege_of_status($domainInfo['status']);
		if ($accessPriv === '')
		{
			$reason = errorMsg(3015, $domainName, $domainInfo['status']);
			mysqli_close($link);
			return false;
		}

		// now, retrieve the user infos
		// keep the unescaped login: the account name rule below is about the
		// characters the client sent, not about the escaped query fragment
		$rawLogin = $login;
		$login = mysqli_real_escape_string($link, $login);
		$query = "SELECT * FROM user where Login='$login'";
		$result = mysqli_query ($link, $query) or die (errorMsgBlock(3006, $query, 'main', $DBName, $DBHost, $DBUserName, mysqli_error($link)));

		if (mysqli_num_rows ($result) == 0)
		{
			if ($AcceptUnknownUser && !nel_is_valid_account_name($rawLogin))
			{
				// Never hand out an account whose name an existing client
				// cannot send back: the login rides the login request query
				// string unencoded. Registration has always refused these.
				$reason = errorMsg(3014, $rawLogin);
				$res = false;
			}
			else if ($AcceptUnknownUser)
			{
				// login doesn't exist, create it
				// nel.user.Email is `UNIQUE NOT NULL DEFAULT ''` and there is no
				// address to write here, so the row gets a placeholder made from
				// the login: left empty, only the first account created this way
				// would insert. The account tool (public_php/account) refuses
				// addresses in the placeholder domain, see tools/account_name.php.
				$password = mysqli_real_escape_string($link, $password);
				$email = mysqli_real_escape_string($link, nel_account_placeholder_email($rawLogin));
				$query = "INSERT INTO user (Login, Password, Email) VALUES ('$login', '$password', '$email')";
				// the error goes to the login log: without the password, and
				// with the error number only, as the text of an error can quote
				// the value that the column refused
				$loggedQuery = "INSERT INTO user (Login, Password, Email) VALUES ('$login', '***', '$email')";
				$result = mysqli_query ($link, $query) or die (errorMsgBlock(3006, $loggedQuery, 'main', $DBName, $DBHost, $DBUserName, 'error '.mysqli_errno($link)));

				// get the user to have his UId
				$query = "SELECT * FROM user WHERE Login='$login'";
				$result = mysqli_query ($link, $query) or die (errorMsgBlock(3006, $query, 'main', $DBName, $DBHost, $DBUserName, mysqli_error($link)));

				if (mysqli_num_rows ($result) == 1)
				{
					$reason = errorMsg(3008, $login);
					$row = mysqli_fetch_assoc ($result);
					$id = $row["UId"];
					$priv = $row["Privilege"];
					$extended = $row["ExtendedPrivilege"];

					// add the default permission, a row for all shards of the domain
					$query = "INSERT INTO permission (UId, DomainId, ShardId, AccessPrivilege) VALUES ('$id', '$domainId', -1, '$accessPriv')";
					$result = mysqli_query ($link, $query) or die (errorMsgBlock(3006, $query, 'main', $DBName, $DBHost, $DBUserName, mysqli_error($link)));

					$res = false;
				}
				else
				{
					$reason = errorMsg(3009, $login);
					$res = false;
				}
			}
			else
			{
				$reason = errorMsg(2001, $login, 'checkUserValidity');
				$res = false;
				$GLOBALS['LoginCredentialRefused'] = true;
			}
		}
		else
		{
			$row = mysqli_fetch_assoc ($result);
			$stored = (string)$row["Password"];
			$password = (string)$password;
			// An account row with no password must never authenticate. The
			// client sends the already crypted password (cp is set on every
			// build), so the check on that path is a plain comparison, and
			// an empty column is matched by an empty password field. Rows
			// like that exist: nel.user.Password is `varchar DEFAULT NULL`,
			// so anything that inserts a user without one -- by hand, by an
			// import, by a half finished registration -- leaves an account
			// anyone can walk into by name alone. Two characters is also the
			// minimum crypt() needs for its salt to mean anything.
			// A password longer than the account tool accepts is refused
			// before crypt(), whose work grows with the length of what it
			// is given.
			if (strlen($stored) < 2 || $password === '' || strlen($password) > accountPasswordMaxLength())
			{
				$reason = errorMsg(2004, 'user');
				$res = false;
				$GLOBALS['LoginCredentialRefused'] = true;
			}
			// compare without leaking where the two values stop matching
			elseif (($cp && hash_equals($stored, $password)) || (!$cp && hash_equals($stored, (string)crypt($password, get_salt($stored)))))
			{
				// Store the real login (with correct case)
				$_GET['login'] = $row['Login'];

				// The password is verified, so the privilege can be
				// trusted now: a dev account asking for debug output
				// gets it without the site-wide $LoginAllowDbg switch.
				// Errors before this point stay gated by the switch.
				global $DisplayDbg;
				if (!$DisplayDbg && isset($_GET['dbg']) && $_GET['dbg'] == 1
					&& strstr((string)$row['Privilege'], ':DEV:'))
					$DisplayDbg = true;
				// check if the user can use this application

				$clientApplication = mysqli_real_escape_string($link, $clientApplication);
				// The access of the account on a shard is what its row for all
				// shards (ShardId -1) holds together with what its row for that
				// shard holds (tools/shard_access.php). The login passes when
				// the row for all shards, or a row for one shard, holds the
				// access the domain status asks for. Which shards are up, and
				// what each asks for, is known to the shard unifier, which
				// applies the same rule to every shard it sends the account to.
				$query = "SELECT * FROM permission WHERE UId='".$row["UId"]."' AND DomainId='$domainId' ORDER BY ShardId";
				$result = mysqli_query ($link, $query) or die (errorMsgBlock(3006, $query, 'main', $DBName, $DBHost, $DBUserName, mysqli_error($link)));
				$permissionRows = array();
				while ($permission = mysqli_fetch_assoc($result))
				{
					$permissionRows[] = $permission;
				}
				if (empty($permissionRows))
				{
					if ($AcceptUnknownUser)
					{
						// add default permission ($accessPriv is the domain
						// status privilege computed above; $domainStatus was
						// never set and would have written an empty privilege)
						$query = "INSERT INTO permission (UId, DomainId, ShardId, AccessPrivilege) VALUES ('".$row["UId"]."', '$domainId', -1, '$accessPriv')";
						$result = mysqli_query ($link, $query) or die (errorMsgBlock(3006, $query, 'main', $DBName, $DBHost, $DBUserName, mysqli_error($link)));

						$reason = errorMsg(3010);
						$res = false;
					}
					else
					{
						// no permission
						$reason = errorMsg(3011, $clientApplication, $domainName);
						$res = false;
					}
				}
				else
				{
					// check the access privilege for the domain
					if (!nel_account_domain_access($permissionRows, $accessPriv))
					{
						// no right to connect
						if ($AcceptUnknownUser)
						{
							// set an additionnal privilege for this player, on
							// the row for all shards (made when there is none):
							// a row for one shard stays what the operator made
							// it. The value is the list of members: appending
							// to an empty SET wrote ",OPEN", an empty member,
							// which strict mode refuses, so the row could never
							// be repaired.
							$grant = nel_account_all_shards_grant($permissionRows, $accessPriv);
							if ($grant['row'] === null)
								$query = "INSERT INTO permission (UId, DomainId, ShardId, AccessPrivilege) VALUES ('".$row["UId"]."', '$domainId', -1, '".$grant['value']."')";
							else
								$query = "UPDATE permission set AccessPrivilege='".$grant['value']."' WHERE PermissionId=".(int)$grant['row']['PermissionId'];
							$result = mysqli_query ($link, $query) or die (errorMsgBlock(3006, $query, 'main', $DBName, $DBHost, $DBUserName, mysqli_error($link)));

							$reason = errorMsg(3012, $accessPriv);
							$res = false;
						}
						else
						{
							// no permission row that holds this access
							$reason = errorMsg(3013, $clientApplication, $domainName, $accessPriv, nel_account_access_text($permissionRows));
							$res = false;
						}
					}
					else
					{

//						// check if the user not already online
//
//						if ($row["State"] != "Offline")
//						{
//							$reason = "$login is already online and ";
//							// ask the LS to remove the client
//							if (disconnectClient ($row["ShardId"], $row["UId"], $tempres))
//							{
//								$reason =  $reason."was just disconnected. Now you can retry the identification (error code 54)";
//
//								$query = "update shard set NbPlayers=NbPlayers-1 where ShardId=".$row["ShardId"];
//								$result = mysqli_query ($link, $query) or die ("Can't execute the query: '$query' errno:".mysqli_errno($link).": ".mysqli_error($link));
//
//								$query = "update user set ShardId=-1, State='Offline' where UId=".$row["UId"];
//								$result = mysqli_query ($link, $query) or die ("Can't execute the query: '$query' errno:".mysqli_errno($link).": ".mysqli_error($link));
//							}
//							else
//							{
//								$reason = $reason."can't be disconnected: $tempres (error code 55)";
//							}
//							$res = false;
//						}
//						else
//						{
						$id = $row["UId"];
						$priv = $row["Privilege"];
						$extended = $row["ExtendedPrivilege"];
						$res = true;
//						}
					}
				}
			}
			else
			{
				$reason = errorMsg(2004, 'user');
				$res = false;
				$GLOBALS['LoginCredentialRefused'] = true;
			}
		}
		mysqli_close($link);
		return $res;
	}

	function askSalt($login, $lang)
	{
		global $PHP_SELF;
		global $DBHost, $DBPort, $DBUserName, $DBPassword, $DBName;
		global $AcceptUnknownUser;

		setMsgLanguage($lang);

		$link = mysqli_connect($DBHost, $DBUserName, $DBPassword, NULL, $DBPort) or die (errorMsgBlock(3004, 'main', $DBHost, $DBUserName));
		nel_mysqli_set_charset($link);
		mysqli_select_db ($link, $DBName) or die (errorMsgBlock(3005, 'main', $DBName, $DBHost, $DBUserName));

		$login = mysqli_real_escape_string($link, $login);
		$query = "SELECT Password FROM user WHERE Login='$login'";
		$result = mysqli_query ($link, $query) or die (errorMsgBlock(3006, $query, 'main', $DBName, $DBHost, $DBUserName, mysqli_error($link)));

		if (mysqli_num_rows ($result) != 1)
		{
			if ($AcceptUnknownUser)
			{
				// just accept the client and return a default salk
				echo "1:AA";
				die;
			}
			else
			{
				die (errorMsgBlock(2001, $login, 'askSalt'));
				// Check if this is not an unconfirmed account
				/*$query = "SELECT GamePassword, Language FROM signup_data WHERE login='$login'";
				$result = mysqli_query($link, $query) or die (errorMsgBlock(3006, $query, 'main', $DBName, $DBHost, $DBUserName, mysqli_error($link)));

				if (mysqli_num_rows($result) == 0)
				{
					// no user record, reject it
					die (errorMsgBlock(2001, $login, 'askSalt'));
				}
				else if (mysqli_num_rows($result) == 1)
				{
					// one unconfirmed record, let the client send the encrypted password to get the corresponding email address
					$row = mysqli_fetch_assoc($result);
					$salt = substr($row['GamePassword'], 0, 2);
				}
				else
				{
					if ($lang == 'unknown')
					{
						// several matching records => display a multi-language message now
						$languages = array();
						while ($row = mysqli_fetch_assoc($result))
						{
							$languages[$row['Language']] = true;
						}
						setMsgLanguage(array_keys($languages));
					}
					die (errorMsgBlock(2003));
				}*/
			}
		}
		else
		{
			$res_array = mysqli_fetch_assoc($result);
			$salt = get_salt($res_array['Password']);
		}

		echo "1:".$salt;
		mysqli_close($link);
	}

