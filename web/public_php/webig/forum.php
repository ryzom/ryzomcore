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

	//
	// INPUT:
	//
	// $user_login		login of the user that consults the forum
	// $shard			shard from which the user connects in
	// $forum			forum to view
	//

	importParam('forum');
	importParam('page');
	global $forum;
	global $page;

	// $page becomes part of the file name below
	if (isset($page) && $page != "" && !safe_index_param($page))
		die("ERROR: Bad parameters");

	check_character_belongs_to_guild($user_login, $forum);

	$forum_dir = build_user_dir($forum, $shard);
	
	// written again when missing, or when an older version wrote it
	$fname = $forum_dir.'forum'.(isset($page) && $page!="" && $page!="0" ? "_$page" : '').'.html';
	if (!webig_page_is_current($fname))
	{
		include_once('thread_utils.php');
		build_forum_page($forum);
	}

	// a page number past the last page still has no file after the rebuild
	// (and fopen(false)/fread(false) is fatal instead of a blank page), and a
	// page past the last one may be one an older version left there
	if (!webig_page_is_current($fname))
		die("INTERNAL ERROR 10");

	$f = fopen($fname, 'r');
	echo fread($f, filesize($fname));
	fclose($f);
?>