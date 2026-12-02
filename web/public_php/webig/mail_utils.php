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

// the sender of a bounce, and the start of its subject
define('WEBIG_MAIL_SERVER', '<i>uiMFMailServer</i>');
define('WEBIG_BOUNCE_SUBJECT', '<i>uiMFUndelivrableMail</i> ');

// -------------------------------------
// add a new thread into user forum index
// -------------------------------------
function add_mail_to_index(&$from, &$to, &$subject, &$index)
{
	global $shard;
	$to_dir = get_user_dir($to, $shard);
	lock_webig_dir($to_dir);
	$to_index = $to_dir.'mail.index';

	use_index($to_index);

	$f = fopen($to_index, 'r+');
	read_next_index($f, $index);
	append_to_index($f, trim($from).'%%'.strtr(trim($subject), "\n", " ").' %%'.displayable_date().'%%1%%'.$index);
	update_next_index($f, $index+1);
	fclose($f);
}

// -------------------------------------
// remove mail
// -------------------------------------
function remove_mail($user, $mails)
{
	global $shard;
	$mail_dir = get_user_dir($user, $shard);
	lock_webig_dir($mail_dir);

	read_index($mail_dir.'mail.index', $header, $array);

	sort($mails);
	$remove_mail = 0;
	$newarray = array(); // removing every mail left this unset
	$removed = array();

	for ($i=0; $i<count($array); ++$i)
		if ($remove_mail >= count($mails) || $array[$i][4] != $mails[$remove_mail])
			$newarray[] = $array[$i];
		else
		{
			$removed[] = trim($array[$i][4]);
			++$remove_mail;
		}

	write_index($mail_dir.'mail.index', $header, $newarray);

	// the page of a removed mail goes aside as the files of a removed thread
	// do: mail.php serves any mail page it finds
	foreach ($removed as $n)
		if (safe_index_param($n) && file_exists($mail_dir."mail_$n.html"))
			rename($mail_dir."mail_$n.html", $mail_dir."_mail_$n.html");

	build_mail_page($user);
}

// -------------------------------------
// create new mail file
// -------------------------------------
function create_mail(&$from, &$to, &$subject, &$content, &$cleancontent, &$index)
{
	global $shard;
	$to_dir = get_user_dir($to, $shard);
	lock_webig_dir($to_dir);

	read_template('mail.html', $mail);
	
	$inst_mailbox = fill_template(array('%%FROM%%', '%%UCFROM%%',   '%%DATE%%',         '%%SUBJECT%%',     '%%CONTENT%%', '%%CLEANCONTENT%%', '%%MAIL%%'),
								array($from,      ucfirst($from), displayable_date(), ucfirst($subject), $content,      $cleancontent,      $index),
								$mail);

	// build mail message
	write_webig_page($to_dir."mail_$index.html", $inst_mailbox);

	$f = fopen($to_dir.'new_mails', 'w');
	fwrite($f, '1');
	fclose($f);

	srand((float) microtime()*1000000);
	$fname = md5(rand());
	global $USERS_DIR;
	if (!@is_dir($USERS_DIR.'/incoming'))
		@mkdir($USERS_DIR.'/incoming');
	$f = @fopen($USERS_DIR.'/incoming/'.$fname, "w");
	if ($f)
	{
		fwrite($f, "shard=$shard to=$to from=$from\n$$$$");
		fclose($f);
	}
}


// -------------------------------------
// rebuild user mail box pages
// -------------------------------------
function build_mail_page($user)
{
	global $shard;

	$user_dir = get_user_dir($user, $shard);
	lock_webig_dir($user_dir);
	$user_index = $user_dir."mail.index";

	// open thread index
	read_index($user_index, $header, $mails);
	
	$num_mails = count($mails);
	$num_per_page = 10;
	$num_pages = (int)(($num_mails+$num_per_page-1) / $num_per_page);

	$mail = $num_mails-1;
	$page = 0;

	$altern_color = array("#333333", "#666666");
	$altern_index = 0;
	
	$links_str = '';

	read_template('mailbox_main.html', $mailbox_main);
	read_template('mailbox_mail.html', $mailbox_mail);

	read_template('browse_link.html', $browse_link);
	
	do
	{
		$num_in_page = 0;
		$inst_mail = '';

		while ($num_in_page < 10 && $mail >= 0)
		{
			$m = &$mails[$mail];
			
			// the sender name comes from what a player sent, so escape it like
			// the subject; %%DATE%% is html this code generated itself
			$subject = ucfirst(displayable_string($m[1]));
			$from = displayable_string($m[0]);
			// a bounce: its sender and the start of its subject are the
			// translated texts post_mail.php wrote (a player has no '<' in
			// the name), the rest of the subject is the player's
			if ($m[0] === WEBIG_MAIL_SERVER)
			{
				$from = WEBIG_MAIL_SERVER;
				if (strncmp($m[1], WEBIG_BOUNCE_SUBJECT, strlen(WEBIG_BOUNCE_SUBJECT)) == 0)
					$subject = WEBIG_BOUNCE_SUBJECT.displayable_string(substr($m[1], strlen(WEBIG_BOUNCE_SUBJECT)));
			}

			$inst_mail .= fill_template(array('%%FROM%%', '%%UCFROM%%',   '%%SUBJECT%%', '%%DATE%%', '%%USER%%',                                    '%%MAIL%%',                          '%%COLOR%%'),
									  array($from,      ucfirst($from), $subject,      $m[2],      htmlspecialchars($user, ENT_QUOTES), htmlspecialchars($m[4], ENT_QUOTES), $altern_color[$altern_index]),
									  $mailbox_mail);

			// step to next message
			++$num_in_page;
			--$mail;
			$altern_index = 1-$altern_index;
		}

		$links_str = '';
		$link_previous = ($page == 0 ? "mailbox.php?page=".$page : "mailbox.php?page=".($page-1));
		for ($i=0; $i<$num_pages; ++$i)
		{
			$link = ($i == $page ? $i+1 : "<a href='mailbox.php?page=$i'>".($i+1)."</a>");
			$links_str .= fill_template(array('%%LINK%%'),
									  array($link),
									  $browse_link);
		}
		$link_next = (($page == $num_pages-1 || $num_pages <= 1) ? "mailbox.php?page=".$page : "mailbox.php?page=".($page+1));

		$inst_mailbox = fill_template(array('%%MAILS%%', '%%PREVIOUS%%', '%%LINKS%%', '%%NEXT%%'),
									array($inst_mail,  $link_previous, $links_str,  $link_next),
									$mailbox_main);

		$pagename = $user_dir."mailbox".($page==0 ? '' : '_'.$page).'.html';

		write_webig_page($pagename, $inst_mailbox);

		++$page;
	}
	while ($mail >= 0);

	remove_webig_pages_from($user_dir, 'mailbox', $page);
}

?>
