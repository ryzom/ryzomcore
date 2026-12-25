<?php

// Ryzom Core - MMORPG Framework <http://ryzom.dev/>
// Copyright (C) 2010  Winch Gate Property Limited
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

if (!isset($UTILS_PHP))
{

// these pages answer the in-game browser: a PHP message names files of the server
ini_set('display_errors', '0');

// import HTTP_GET_VARS as _GET if _GET doesn't exist
if (!isset($_GET) && isset($HTTP_GET_VARS))
	$_GET = &$HTTP_GET_VARS;

// import HTTP_POST_VARS as _GET if _POST doesn't exist
if (!isset($_POST) && isset($HTTP_POST_VARS))
	$_POST = &$HTTP_POST_VARS;

$allowCookies = false;

// import HTTP_POST_VARS as _GET if _POST doesn't exist
if ($allowCookies && !isset($_COOKIE) && isset($HTTP_COOKIE_VARS))
	$_COOKIE = &$HTTP_COOKIE_VARS;

// -------------------------------------
// import HTTP param (from a GET or POST, or left if already set...)
// -------------------------------------
function importParam($var, $secureValue = true)
{
	if (!$secureValue && isset($GLOBALS[$var]))
		return;

	global	$allowCookies, $_GET, $_POST, $_COOKIE;

	if (isset($_GET[$var]))
		$GLOBALS[$var] = $_GET[$var];
	else if (isset($_POST[$var]))
		$GLOBALS[$var] = $_POST[$var];
	else if ($allowCookies && isset($_COOKIE[$var]))
		$GLOBALS[$var] = $_COOKIE[$var];
	else
	{
		//die("Missing arg '$var'");
		unset($GLOBALS[$var]);
	}

	// every parameter of these pages is one value: a list (name[]=) would
	// reach the string functions as an array
	if (isset($GLOBALS[$var]) && !is_string($GLOBALS[$var]))
		die("ERROR: Bad parameters");
}

// The longest subject and text a player can post, in bytes. A mail is kept
// three times over in its file, and each post is rebuilt into the pages of
// its thread, so the size of what is posted has to stop somewhere.
// The subject fields take 128 characters (maxlength in the templates), at most
// 4 bytes each in UTF-8, and a reply or a forward adds "Re: " or "Tr: ".
define('WEBIG_MAX_SUBJECT_BYTES', 520);
define('WEBIG_MAX_CONTENT_BYTES', 16384);

// Puts the values in the %%NAME%% places of a template in one pass, with the
// arguments of str_replace(): a value that itself holds %%CONTENT%% stays as
// it is, where str_replace() with lists would fill it in again.
function fill_template($places, $values, $template)
{
	return strtr($template, array_combine($places, $values));
}

// -------------------------------------
// export HTTP param, as if user sent var in a POST
// -------------------------------------
function exportParam($var, $value)
{
	global	$_POST;
	$_POST[$var] = $value;
}


// always sent by client
importParam('user_login');
importParam('shard');
importParam('session_cookie');
global $user_login;
global $shard;
global $session_cookie;

if (isset($user_login))
{
	$user_login = trim($user_login);
}
if (isset($session_cookie))
{
	$session_cookie = stripslashes($session_cookie);
}

include_once('config.php');

$UTILS_PHP = 1;

// -------------------------------------
// read an index
// -------------------------------------
function read_index($file, &$header, &$array)
{
	// always hand back an array: an index that exists but holds no rows
	// (fresh mailbox, everything removed) left the caller's variable unset
	$array = array();

	if (!file_exists($file))
	{
		$header = '';
		return;
	}

	$f = fopen($file, 'r');

	// read the header and the rows as whole lines: a long thread subject or
	// post cut at a fixed length would make its tail read as another row,
	// under any name
	$header = fgets($f);

	while (!feof($f))
	{
		// get a new line
		$line = trim((string)fgets($f));

		// check line is not empty
		if ($line == "")
			continue;

		// explode line
		$array[] = explode('%%', $line);
	}

	fclose($f);
}

// -------------------------------------
// write an index
// -------------------------------------
function write_index($file, $header, &$array)
{
	$f = fopen($file, 'w');

	fwrite($f, str_pad(trim($header), 256));
	fwrite($f, "\n");

	if (count($array) > 0)
	{
		foreach ($array as $l)
		{
			fwrite($f, trim(join('%%', $l)));
			fwrite($f, "\n");
		}
	}

	fclose($f);
}


// -------------------------------------
// write an index
// -------------------------------------
function use_index($file)
{
	if (!file_exists($file))
	{
		$f = fopen($file, 'w');
		update_next_index($f, 0);
		fclose($f);
	}
}



// -------------------------------------
// write an index
// -------------------------------------
function read_next_index($f, &$index)
{
	fseek($f, 0, SEEK_SET);
	$index = (int)fgets($f, 512);
}

// -------------------------------------
// write an index
// -------------------------------------
function update_next_index($f, $index)
{
	fseek($f, 0, SEEK_SET);

	fwrite($f, str_pad($index, 256));
	fwrite($f, "\n");
}

// -------------------------------------
// write an index
// -------------------------------------
function append_to_index($f, $line)
{
	fseek($f, 0, SEEK_END);

	// the whole row: the caps of the posting pages bound it, and a row cut
	// here lost its date column
	fwrite($f, $line);
	fwrite($f, "\n");
}




// -------------------------------------
// write html prolog
// -------------------------------------
function write_prolog($f, $title)
{
	fwrite($f, "<html><head><title>$title</title></head><body>\n");
}

// -------------------------------------
// write html epilog
// -------------------------------------
function write_epilog($f)
{
	fwrite($f, "</body></html>\n");
}




// -------------------------------------
// pages written for the in-game browser
// -------------------------------------
// The mailbox, mail, forum and thread pages are written once and served as
// they are. Older versions of these pages wrote text of players into them
// unescaped, and in the in-game browser of a trusted host markup is Lua, so
// every page starts with this mark and a page without it is not served as it
// is: a list is written again from its index, and a mail, whose text has no
// index, is shown as plain text.
define('WEBIG_PAGE_MARK', "<!-- webig 2 -->\n");

function write_webig_page($name, $content)
{
	// written beside it and renamed over it: a reader gets the old page or
	// the new one, never a part
	$tmp = $name.'.tmp';
	file_put_contents($tmp, WEBIG_PAGE_MARK.$content);
	rename($tmp, $name);
}

// removes the pages <prefix>_<P>.html from number $first on, which a longer
// list left behind (page 0 has no number and is always written)
function remove_webig_pages_from($dir, $prefix, $first)
{
	$pattern = '/^'.preg_quote($prefix, '/').'_([0-9]+)\.html\z/';
	if ($d = @opendir($dir))
	{
		while (($file = readdir($d)) !== false)
			if (preg_match($pattern, $file, $regs) && (int)$regs[1] >= $first)
				@unlink($dir.$file);
		closedir($d);
	}
}

// -------------------------------------
// lock of a folder of mail or forum files
// -------------------------------------
// The functions that change a folder (a player's mail, a guild's forum) read
// its index, change it and write it back, and build its pages from it. Each
// takes the lock of the folder first, and the request holds it until it
// ends, so that two requests never write back each other's older copy nor
// hand out one number twice.
function lock_webig_dir($dir)
{
	static $locks = array();
	if (isset($locks[$dir]))
		return;
	$f = fopen($dir.'index.lock', 'c');
	if (!$f || !flock($f, LOCK_EX))
		die("INTERNAL ERROR 11");
	$locks[$dir] = $f;
}

// true when the page exists and this version of the pages wrote it
function webig_page_is_current($name)
{
	if (!file_exists($name))
		return false;
	$f = fopen($name, 'r');
	if (!$f)
		return false;
	$head = fread($f, strlen(WEBIG_PAGE_MARK));
	fclose($f);
	return $head === WEBIG_PAGE_MARK;
}

// -------------------------------------
// read template file
// -------------------------------------
function read_template($file, &$template)
{
	global	$TEMPLATE_DIR;
	$filename = $TEMPLATE_DIR.'/'.$file;
	$f = fopen($filename, 'r');
	$template = fread($f, filesize($filename));
	fclose($f);
}



// -------------------------------------
// redirect
// -------------------------------------
function redirect($url, $time=0)
{
	$url = htmlspecialchars($url, ENT_QUOTES);
	$time = (int)$time;
	echo "<html><head><title>Redirecting...</title>\n";
	echo "<meta http-equiv='refresh' content='$time; URL=$url'>\n";
	echo "</head>\n";
	echo "<body></body></html>\n";
}



// -------------------------------------
// convert to forum name
// -------------------------------------
function convert_forum_name($str)
{
	return ucfirst(strtr($str, '_', ' '));
}


// -------------------------------------
// clean string
// -------------------------------------
// The (string) casts below: the optional request params arrive as null
// when absent (importParam unsets them, `global` re-creates them null),
// and php 8.1 deprecation-warns on null hitting an internal string
// function -- with display_errors that text lands in the in-game browser.
function clean_string($str)
{
	return strtr((string)$str, array("\n" => '', '%' => '\%'));
}

// -------------------------------------
// clean content
// -------------------------------------
function clean_content($str)
{
	return strtr((string)$str, array("\n" => '\n', '%' => '\%'));
}

// -------------------------------------
// displayable string
// -------------------------------------
function displayable_string($str)
{
	return nl2br(htmlspecialchars(stripslashes((string)$str), ENT_QUOTES));
}

// -------------------------------------
// displayable string
// -------------------------------------
function displayable_content($str)
{
	return htmlspecialchars(stripcslashes((string)$str), ENT_QUOTES);
}

// -------------------------------------
// displayable string
// -------------------------------------
function displayable_date()
{
	return "<i>date#".date("y/m/d")."</i> ".date("H:i");
}





function matchParam($var, $param, &$value)
{
	$plen = strlen($param);
	if (!strncmp($param, $var, $plen))
	{
		$value = trim(substr($var, $plen));
		return true;
	}
	return false;
}


function nameToFile($name)
{
	$r = '';
	for ($i=0; $i<strlen($name); ++$i)
	{
		if ($name[$i] == ' ')
			$r .= '_';
		// '/', '\' and '.' would give the name a meaning to the file system,
		// so they are escaped along with '%' and the non printable range
		else if ($name[$i] == '%' || $name[$i] == '/' || $name[$i] == '\\' || $name[$i] == '.'
			|| $name[$i] <= chr(32) || $name[$i] >= chr(127))
			$r .= sprintf("%%%02x", ord($name[$i]));
		else
			$r .= $name[$i];
	}
	return $r;
}

// -------------------------------------
// check a value that is about to become one component of a path
// -------------------------------------
function safe_path_component($value)
{
	if (!is_string($value) || $value === '')
		return false;
	if (strpbrk($value, "/\\\0") !== false)
		return false;
	if ($value === '.' || $value === '..')
		return false;
	return true;
}

// -------------------------------------
// check a value that is about to become part of a file name, and that the
// callers all treat as an index number
// -------------------------------------
function safe_index_param($value)
{
	// \z: a '$' would also take the number with a newline after it
	return is_string($value) && preg_match('/^[0-9]{1,10}\z/', $value);
}

function nameToURL($name)
{
	$r = '';
	for ($i=0; $i<strlen($name); ++$i)
	{
		if ($name[$i] == ' ')
			$r .= '%20';
		else
			$r .= $name[$i];
	}
	return $r;
}

function nameFromURL($name)
{
	return rawurldecode($name);
}

function fileToName($file)
{
	$n = '';
	for ($p=0; $p<strlen($file); ++$p)
	{
		if ($file[$p] == '%' && $file[$p+1] != '%')
		{
			$b = $file[++$p];
			$b .= $file[++$p];
			list($c) = sscanf($b, "%x");
			$n .= chr($c);
		}
		else if ($file[$p] == '_')
		{
			$n .= ' ';
		}
		else
		{
			$n .= $file[$p];
		}
	}
	return $n;
}


// -------------------------------------
// get user home directory
// -------------------------------------
function get_user_dir($user, $shard)
{
	if ($user == "" || $shard == "")
		die("INTERNAL ERROR CODE 1");

	global	$USERS_DIR;

	$user = nameToFile($user);

	// both halves come from the request; refuse anything that would step out
	// of $USERS_DIR instead of building the path from it
	if (!safe_path_component($user) || !safe_path_component($shard))
		die("INTERNAL ERROR CODE 1");

	return $USERS_DIR.'/'.strtolower($shard).'/'.substr(strtolower($user), 0, 2).'/'.strtolower($user).'/';
}

// -------------------------------------
// build user home directory
// -------------------------------------
function build_user_dir($user, $shard)
{
	global	$USERS_DIR;

	$dir = get_user_dir($user, $shard);
	if (is_dir($dir))
		return $dir;

	// the folders are made from $USERS_DIR down: the ones above it can be out of
	// reach (open_basedir), where is_dir() fails and mkdir() refuses
	$cur = rtrim($USERS_DIR, '/');
	foreach (explode('/', trim(substr($dir, strlen($cur)), '/')) as $part)
	{
		$cur .= '/'.$part;
		// 0777 made the mail/forum tree world-writable on multi-user
		// hosts, so a neighbour process could plant a session file.
		if (!is_dir($cur) && !@mkdir($cur, 0750) && !is_dir($cur))
			die("INTERNAL ERROR CODE 3");
	}
	return $dir;
}

include_once('../login/config.php');

// -------------------------------------
// connect to DB server and select ring DB
// -------------------------------------
function connect_to_ring_db()
{
	global $DBHost, $DBPort, $RingDBUserName, $RingDBPassword, $RingDBName;
	$ringDb = mysqli_connect($DBHost, $RingDBUserName, $RingDBPassword, NULL, $DBPort) or die("can't connect to ring db");
	if (function_exists('nel_mysqli_set_charset'))
		nel_mysqli_set_charset($ringDb);
	mysqli_select_db($ringDb, $RingDBName) or die("can't select ring db");
	return $ringDb;
}

// -------------------------------------
// user_login=character_name => ring_live.characters[user_login].guild_id
// test ring_live.guilds[guild_id].guild_name == $forum
// -------------------------------------
function check_character_belongs_to_guild($charName, $guildName)
{
	global $shard;

	$ringDb = connect_to_ring_db();
	$charName = mysqli_real_escape_string($ringDb, $charName);
	// a name is unique on its home mainland only: the character is the one
	// of the shard of the request
	$res = mysqli_query($ringDb,
	"SELECT guilds.guild_name FROM guilds
	JOIN characters ON characters.guild_id=guilds.guild_id
	WHERE char_name='$charName' AND characters.home_mainland_session_id=".intval($shard))
		or die("Can't query guild");
	$row = mysqli_fetch_row($res);
	if (!isset($row))
		die("Guild not found");
	// byte comparison: '!=' compares two numeric-looking names as numbers
	if ($row[0] !== (string)$guildName)
		die("ACCESS DENIED");
}

$remote_addr = $_SERVER['REMOTE_ADDR'];

// if ($remote_addr == "213.208.119.226" || $remote_addr == "38.117.236.132")
// internal_check used to answer for any caller; leave it off
// unless the site operator explicitly re-enables it below.
if (false)
{
	importParam('internal_check');
	global $internal_check;
	if ($internal_check)
	{
		echo "INTERNAL CHECK\n";
		die("$internal_check:1");
	}
}



/*
 * check user is valid
 */
// if ($user_login == "support" && ($remote_addr == "192.168.1.153" || $remote_addr == "192.168.3.1") ||
//	$remote_addr == "127.0.0.1" )
if (false)
{ 
	echo "SUPPORT MODE!";
	// do not check "support" email that come from rsweb 
	//echo $_SERVER['REMOTE_ADDR']; 
	//die();
	importParam('translate_user_login');
	global $translate_user_login;
	if (isset($translate_user_login))
		$user_login = $translate_user_login;
} 
else 
{
    // if (!strstr($HTTP_SERVER_VARS['HTTP_USER_AGENT'], 'Ryzom'))
    //     die("ERROR: Bad parameters");
	$udir = get_user_dir($user_login, $shard); 
	$ufile = $udir.'session'; 
	if (is_dir($udir) && file_exists($ufile)) 
	{ 
		$file = fopen($ufile, 'r');
		if (!$file)
			die("ERROR: Not logged");
		$server_cookie = trim(fgets($file, 1024));
		fclose($file);
		// An empty session file used to authenticate a caller that sent no
		// cookie at all, and '!=' compares two numeric looking strings as
		// numbers; require both sides and compare them as strings.
		if ($server_cookie === '' || !isset($session_cookie) || !is_string($session_cookie)
			|| !hash_equals($server_cookie, $session_cookie))
			die("ERROR: Authentication failed");

		// The shard removes the session file at the logout, but a file stays
		// when it could not (a crash, the mail service away at that moment).
		// The login it holds must still be the account's current one, and the
		// character of that name on this shard must be of that account.
		// (The file holds the cookie in quotes, the ring database without.)
		$ringDb = connect_to_ring_db();
		$res = mysqli_query($ringDb, "SELECT ring_users.current_status FROM ring_users
			JOIN characters ON characters.user_id=ring_users.user_id
			WHERE ring_users.cookie='".mysqli_real_escape_string($ringDb, trim($server_cookie, "'"))."'
			AND characters.char_name='".mysqli_real_escape_string($ringDb, $user_login)."'
			AND characters.home_mainland_session_id=".intval($shard))
			or die("ERROR: Not logged");
		$row = mysqli_fetch_row($res);
		if (!$row || ($row[0] !== 'cs_logged' && $row[0] !== 'cs_online'))
			die("ERROR: Not logged");

		// mail text, and the cookie in the address of every page
		header('Cache-Control: no-store');
	}
	else 
	{ 
		die("ERROR: Not logged"); 
	} 
} 
 
}
?>