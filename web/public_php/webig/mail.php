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

	include_once('utils.php');

	unset($user);
	$user = $user_login;

	importParam('msg');
	global $msg;

	// $msg becomes part of the file name below
	if (!isset($msg) || !safe_index_param($msg))
		die("ERROR: Bad parameters");

	$user_dir = get_user_dir($user, $shard);
	$fname = $user_dir."mail_$msg.html";
	if (!is_dir($user_dir) || !file_exists($fname))
	{
		include_once('mailbox.php');
		die();
	}

	if (!webig_page_is_current($fname))
	{
		// written by an older version of these pages, which did not escape
		// what players sent: its text only
		$text = html_entity_decode(strip_tags(file_get_contents($fname)), ENT_QUOTES | ENT_HTML5, 'UTF-8');
		echo "<html><body>".nl2br(htmlspecialchars(trim($text), ENT_QUOTES | ENT_SUBSTITUTE))."</body></html>";
		die();
	}

	$f = fopen($fname, 'r');
	echo fread($f, filesize($fname));
	fclose($f);

	/* display_time(); */
?>