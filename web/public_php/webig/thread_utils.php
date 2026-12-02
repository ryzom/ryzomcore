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




// -------------------------------------
// add a new thread into user forum index
// -------------------------------------
function add_thread_to_forum_index(&$from, &$to, &$subject, &$index)
{
	global $shard;
	$to_dir = get_user_dir($to, $shard);
	lock_webig_dir($to_dir);
	$to_index = $to_dir.'forum.index';

	use_index($to_index);

	$f = fopen($to_index, 'r+');
	read_next_index($f, $index);
	// the date call was trapped inside the single-quoted string, so every
	// topic row stored the literal text ".displayable_date()." as its date
	append_to_index($f, trim($from).'%%'.strtr(trim($subject), "\n", " ").' %%'.displayable_date().'%%1%%'.$index);
	update_next_index($f, $index+1);
	fclose($f);
}


// -------------------------------------
// create new thread index
// -------------------------------------
function create_thread(&$from, &$to, &$subject, &$index)
{
	global $shard;
	$to_dir = get_user_dir($to, $shard);
	lock_webig_dir($to_dir);

	// build mail message
	$array = array();
	write_index($to_dir."thread_$index.index", trim($from).'%%'.strtr(trim($subject), "\n", " ").' %%'.displayable_date(), $array);
}

// -------------------------------------
// remove thread
// -------------------------------------
function remove_thread($forum, $thread)
{
	global $shard;
	$forum_dir = get_user_dir($forum, $shard);
	lock_webig_dir($forum_dir);

	read_index($forum_dir.'forum.index', $header, $array);

	$newarray = array(); // removing the only thread left this unset
	for ($i=0; $i<count($array); ++$i)
		if (trim($array[$i][4]) != trim($thread))
			$newarray[] = $array[$i];

	write_index($forum_dir.'forum.index', $header, $newarray);

	// the files of this thread only: thread_N.index and its pages
	// thread_N.html, thread_N_P.html, not those of thread N0, N00 and so on
	// (the callers keep $thread to digits)
	$pattern = '/^thread_'.preg_quote((string)$thread, '/').'(_[0-9]+)?\.(index|html)$/';

	if ($dir = @opendir($forum_dir))
	{
		while($file = readdir($dir))
			if (preg_match($pattern, $file))
				rename($forum_dir.$file, $forum_dir.'_'.$file);

		closedir($dir);
	}

	build_forum_page($forum);
}

// -------------------------------------
// add post to thread
// -------------------------------------
function add_post(&$from, &$to, &$content, &$index, &$last_date)
{
	global $shard;
	$to_dir = get_user_dir($to, $shard);
	lock_webig_dir($to_dir);

	// build mail message
	$last_date = displayable_date();
	$fname = $to_dir."thread_$index.index";
	$f = fopen($fname, "a+");
	append_to_index($f, trim($from).'%%'.trim($content).' %%'.$last_date);
	fclose($f);
}

// -------------------------------------
// remove post
// -------------------------------------
function remove_post($forum, $thread, $posts)
{
	global $shard;
	$forum_dir = get_user_dir($forum, $shard);
	lock_webig_dir($forum_dir);

	read_index($forum_dir.'thread_'.$thread.'.index', $header, $array);

	sort($posts);
	$remove_post = 0;
	$newarray = array(); // removing every post left this unset

	for ($i=0; $i<count($array); ++$i)
		if ($remove_post >= count($posts) || $i != $posts[$remove_post])
			$newarray[] = $array[$i];
		else
			++$remove_post;

	write_index($forum_dir.'thread_'.$thread.'.index', $header, $newarray);

	build_thread_page($forum, $thread, $num_posts);
	update_forum_index($forum, $thread, $num_posts, "");
	build_forum_page($forum);
}


// -------------------------------------
// update forum index after a thread is modified
// -------------------------------------
function update_forum_index($user, $thread, $num_posts, $last_date)
{
	global $shard;
	$user_dir = get_user_dir($user, $shard);
	lock_webig_dir($user_dir);
	$user_index = $user_dir.'forum.index';

	// read forum index
	read_index($user_index, $header, $threads);

	// search for thread line
	for ($i=0; $i<count($threads); ++$i)
	{
		if (trim($threads[$i][4]) == trim($thread))
		{
			$threads[$i][2] = $last_date;
			$threads[$i][3] = $num_posts;
		}
	}

	// write forum index
	write_index($user_index, $header, $threads);
}



// -------------------------------------
// rebuild whole forum index
// -------------------------------------
function build_forum_index($forum)
{
	global $shard;
	$forum_dir = get_user_dir($forum, $shard);
	lock_webig_dir($forum_dir);
	$forum_index = $forum_dir.'forum.index';

	read_index($forum_index, $header, $threads);

	$threads = array();
	$browse_dir = opendir($forum_dir);
	while ($browse_dir && ($browse_file = readdir($browse_dir)))
	{
		if (preg_match('/^thread_([0-9]*)\.index/', $browse_file, $regs)) // ereg went away with php 7
		{
			echo "added $browse_file to forum<br>\n";
			$index = $regs[1];
			read_index($forum_dir.$browse_file, $fheader, $posts);

			$fhdr = explode('%%', $fheader);

			$threads[$index] = trim($fhdr[0]).'%%'.trim($fhdr[1]).'%%'.trim($fhdr[2]).'%%'.count($posts).'%%'.$index;
		}
	}

	$icontent = array();
	for ($i=0; $i<$header; ++$i)
	{
		if ($threads[$i] == '')
			continue;

		$icontent[] = array($threads[$i]);
	}

	write_index($forum_index, $header, $icontent);

	build_forum_page($forum);
}

// -------------------------------------
// recover all deleted threads
// -------------------------------------
function recover_thread($forum)
{
	global $shard;
	$forum_dir = get_user_dir($forum, $shard);
	lock_webig_dir($forum_dir);

	$browse_dir = opendir($forum_dir);
	while ($browse_dir && ($browse_file = readdir($browse_dir)))
	{
		if (preg_match('/^_thread_([0-9]*)\.(index|html)/', $browse_file)) // ereg went away with php 7
		{
			echo "recover file $browse_file<br>\n";
			rename($forum_dir.'/'.$browse_file, $forum_dir.'/'.substr($browse_file, 1));
		}
	}

	build_forum_index($forum);
}

// -------------------------------------
// recover all deleted threads
// -------------------------------------
function recover_one_thread($forum, $thread)
{
	global $shard;
	$forum_dir = get_user_dir($forum, $shard);
	lock_webig_dir($forum_dir);

	if (file_exists($forum_dir.$thread))
	{
		rename($forum_dir.$thread, $forum_dir.substr($thread, 1));
		build_forum_index($forum);
	}
	else if (file_exists($forum_dir.'_thread_'.$thread.'.index'))
	{
        $file = 'thread_'.$thread.'.index';
        rename($forum_dir.'_'.$file, $forum_dir.$file);

        if (file_exists($forum_dir.'_thread_'.$thread.'.html'))
        {
                $file = 'thread_'.$thread.'.html';
                rename($forum_dir.'_'.$file, $forum_dir.$file);
        }

        build_forum_index(nameToFile($forum));
	}
}

// -------------------------------------
// rename forum
// -------------------------------------
function rename_forum($forum, $into)
{
	global $shard;

	$olddir = build_user_dir($forum);
	$newdir = build_user_dir($into);

	$dir = opendir($olddir);
	while ($dir && ($file = readdir($dir)))
		$files[] = $file;

	foreach ($files as $file)
	{
		copy($olddir.'/'.$file, $newdir.'/'.$file);
		delete($olddir.'/'.$file);
	}

	build_forum_page($into);
}



// -------------------------------------
// rebuild user mail box pages
// -------------------------------------
function build_forum_page($forum)
{
	global $shard;
	$forum_dir = get_user_dir($forum, $shard);
	lock_webig_dir($forum_dir);
	$forum_index = $forum_dir.'forum.index';

	// open forum index
	read_index($forum_index, $header, $threads);

	$num_threads = count($threads);
	$num_per_page = 10;
	$num_pages = (int)(($num_threads+$num_per_page-1) / $num_per_page);

	$thread = $num_threads-1;
	$num_in_page = 0;
	$page = 0;

	$altern_color = array("#333333", "#666666");

	$links_str = '';

	read_template('forum_main.html', $forum_main);
	read_template('forum_topic.html', $forum_topic);

	read_template('browse_link.html', $browse_link);

	do
	{
		$inst_topic = '';
		$num_in_page = 0;
		$altern_index = 0;

		while ($num_in_page < 10 && $thread >= 0)
		{
			$t = &$threads[$thread];

			// replace in topic -- the sender name and the counters come from
			// what a player posted, so escape them like the subject
			$subject = ucfirst(displayable_string($t[1]));
			$sender = displayable_string($t[0]);

			// %%DATE%% is html this code generated itself, leave it alone
			$inst_topic .= fill_template(array('%%SUBJECT%%',     '%%SENDER%%', '%%UCSENDER%%',   '%%NUMPOSTS%%',                      '%%DATE%%', '%%FORUM%%', 									'%%UCFORUM%%',              								'%%THREAD%%',                        '%%COLOR%%'),
									   array(ucfirst($subject), $sender,      ucfirst($sender), htmlspecialchars($t[3], ENT_QUOTES), $t[2],      htmlspecialchars(nameToURL($forum), ENT_QUOTES),	htmlspecialchars(convert_forum_name($forum), ENT_QUOTES),	htmlspecialchars($t[4], ENT_QUOTES), $altern_color[$altern_index]),
									   $forum_topic);

			// step to next thread
			++$num_in_page;
			--$thread;
			$altern_index = 1-$altern_index;
		}

		$links_str = '';
		$link_previous = ($page == 0 ? "forum.php?page=".$page : "forum.php?page=".($page-1));
		for ($i=0; $i<$num_pages; ++$i)
		{
			$link = ($i == $page ? $i+1 : "<a href='forum.php?page=$i'>".($i+1)."</a>");
			$links_str .= fill_template(array('%%LINK%%'),
									  array($link),
									  $browse_link);
		}
		$link_next = (($page == $num_pages-1 || $num_pages <= 1) ? "forum.php?page=".$page : "forum.php?page=".($page+1));

		// replace in forum -- the forum is a guild name a player chose, so it
		// gets escaped everywhere it lands in the page
		$inst_forum = fill_template(array('%%TOPICS%%', '%%FORUM_POST%%', 						'%%FORUM%%', 									'%%UCFORUM%%',              								'%%PREVIOUS%%', '%%LINKS%%', '%%NEXT%%'),
							   	  array($inst_topic,  htmlspecialchars($forum, ENT_QUOTES),	htmlspecialchars(nameToURL($forum), ENT_QUOTES),	htmlspecialchars(convert_forum_name($forum), ENT_QUOTES),	$link_previous, $links_str,  $link_next),
							   	  $forum_main);

		$pagename = $forum_dir.'forum'.($page==0 ? '' : '_'.$page).'.html';

		write_webig_page($pagename, $inst_forum);

		++$page;

	}
	while ($thread >= 0);

	remove_webig_pages_from($forum_dir, 'forum', $page);
}







// -------------------------------------
// rebuild user mail box pages
// -------------------------------------
function build_thread_page($forum, $thread, &$num_posts)
{
	global $shard;

	// the index names the files this writes and goes into the links in them
	if (!safe_index_param((string)$thread))
		die("ERROR: Bad parameters");

	$thread_dir = get_user_dir($forum, $shard);
	lock_webig_dir($thread_dir);
	$thread_index = $thread_dir."thread_$thread.index";

	// open thread index
	read_index($thread_index, $header, $posts);

	$header = explode('%%', $header);

	$thread_subject = isset($header[1]) ? $header[1] : '';

	$num_posts = count($posts);
	$num_per_page = 10;
	$num_pages = (int)(($num_posts+$num_per_page-1) / $num_per_page);

	$post = 0;
	$page = 0;

	$altern_color = array("#333333", "#666666");
	$altern_index = 0;

	$links_str = '';

	read_template('topic_main.html', $topic_main);
	read_template('topic_post.html', $topic_post);

	read_template('browse_link.html', $browse_link);

	do
	{
		$num_in_page = 0;
		$inst_post = '';

		while ($num_in_page < 10 && $post < $num_posts)
		{
			$p = &$posts[$post];

			// the sender name comes from what a player posted, so escape it
			// like the content; %%DATE%% is html this code generated itself
			$content = nl2br(displayable_content($p[1]));
			$sender = displayable_string($p[0]);

			$inst_post .= fill_template(array('%%FORUM%%', 										'%%UCFORUM%%',              								'%%SENDER%%', '%%UCSENDER%%',   '%%DATE%%', '%%CONTENT%%', '%%POST%%', '%%COLOR%%'),
									  array(htmlspecialchars(nameToURL($forum), ENT_QUOTES),	htmlspecialchars(convert_forum_name($forum), ENT_QUOTES),	$sender,      ucfirst($sender), $p[2],      $content,      $post,      $altern_color[$altern_index]),
									  $topic_post);

			// step to next post
			++$num_in_page;
			++$post;
			$altern_index = 1-$altern_index;
		}

		$links_str = '';
		$link_previous = ($page == 0 ? "thread.php?thread=$thread&page=".$page : "thread.php?thread=$thread&page=".($page-1));
		for ($i=0; $i<$num_pages; ++$i)
		{
			$link = ($i == $page ? $i+1 : "<a href='thread.php?thread=$thread&page=$i'>".($i+1)."</a>");
			$links_str .= fill_template(array('%%LINK%%'),
									  array($link),
									  $browse_link);
		}
		$link_next = (($page == $num_pages-1 || $num_pages <= 1) ? "thread.php?thread=$thread&page=".$page : "thread.php?thread=$thread&page=".($page+1));

		// the subject is what a player typed when the thread was opened, and it
		// went into the index unescaped, so escape it on the way back out
		$safe_subject = ucfirst(displayable_string($thread_subject));
		// the subject as a query value of the reply link: encoded, or a & or a #
		// in it would change the thread the replies go to
		$url_subject = htmlspecialchars(rawurlencode(ucfirst(trim(stripslashes((string)$thread_subject)))), ENT_QUOTES);

		$inst_topic = fill_template(array('%%POSTS%%', '%%FORUM_POST%%', 						'%%FORUM%%', 									'%%UCFORUM%%', 												'%%THREAD%%', 									'%%PREVIOUS%%', '%%LINKS%%', '%%NEXT%%', '%%SUBJECT%%', '%%URLSUBJECT%%'),
							   	  array($inst_post,  htmlspecialchars($forum, ENT_QUOTES),	htmlspecialchars(nameToURL($forum), ENT_QUOTES),	htmlspecialchars(convert_forum_name($forum), ENT_QUOTES),	htmlspecialchars($thread, ENT_QUOTES), 		$link_previous, $links_str,  $link_next, $safe_subject, $url_subject),
							   	  $topic_main);

		$pagename = $thread_dir."thread_$thread".($page==0 ? '' : '_'.$page).'.html';

		write_webig_page($pagename, $inst_topic);

		++$page;
	}
	while ($post < $num_posts);

	remove_webig_pages_from($thread_dir, "thread_$thread", $page);
}


?>