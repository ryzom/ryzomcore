<?php

// Customer support page of the in-game support window (cs_browser, the SUPPORT entry of the game menu).
//
// The client loads /ticket_system/index.php?mode=load from the web server of the shard. With a form it sends the
// login of the player, which ties the ticket to the account (tools/support_ticket.php), so what needs the login is
// a form here and never a link. Tickets are taken when support_tickets is set in the account tool.

ini_set('display_errors', '0');

require_once dirname(__DIR__) . '/tools/account_common.php';
require_once dirname(__DIR__) . '/tools/support_ticket.php';

function h($s)
{
	return htmlspecialchars((string)$s, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
}

$isPost = isset($_SERVER['REQUEST_METHOD']) && $_SERVER['REQUEST_METHOD'] === 'POST';
$mode = (isset($_GET['mode']) && is_string($_GET['mode'])) ? $_GET['mode'] : 'load';
$categories = supportTicketCategories();
$category = '';
foreach (array($_GET, $_POST) as $params)
{
	if (isset($params['category']) && is_string($params['category']) && isset($categories[$params['category']]))
		$category = $params['category'];
}

// The NeL database, when this host has it and the shard takes tickets
$nelDb = null;
// A database that does not answer is not a shard without tickets
$broken = false;
if (file_exists(dirname(__DIR__) . '/config.php') && file_exists(dirname(__DIR__) . '/role_service')
	&& file_exists(dirname(__DIR__) . '/role_domain'))
{
	require_once dirname(__DIR__) . '/config.php';
	try
	{
		$db = $cfg['db']['shard'];
		$nelDb = getDatabase($db['host'], $db['port'], $db['user'], $db['pass'], $db['name']);
		if (!supportTicketsEnabled($nelDb))
			$nelDb = null;
	}
	catch (PDOException $e)
	{
		error_log('support tickets: ' . $e->getMessage());
		$nelDb = null;
		$broken = true;
	}
}

$message = '';
$text = '';
$sent = false;
$tickets = null;

if ($isPost && $nelDb && ($mode === 'mine' || ($mode === 'submit' && $category !== '')))
{
	try
	{
		$db = $cfg['db']['ring'];
		$writer = supportTicketWriter(getDatabase($db['host'], $db['port'], $db['user'], $db['pass'], $db['name']), $_POST);
		if ($mode === 'submit')
		{
			$text = (isset($_POST['problem']) && is_string($_POST['problem'])) ? $_POST['problem'] : '';
			$problem = supportTicketText($text);
			if ($writer === null)
				$message = 'Your ticket was not sent: the server does not know who you are. Your login may have ended, or your game is an older version that does not tell the server who writes.';
			else if ($problem === null)
				$message = 'Your ticket was not sent: it can have ' . SUPPORT_TICKET_MAX_TEXT . ' characters at most.';
			else if ($problem === '')
				$message = 'Your ticket was not sent: please describe your problem.';
			else if (!supportTicketCreate($nelDb, $writer, $category, $problem, supportTicketDetails($_POST)))
				$message = 'Your ticket was not sent: you have sent many tickets lately. Please try again later.';
			else
				$sent = true;
		}
		else if ($writer === null)
			$message = 'The server does not know who you are. Your login may have ended, or your game is an older version that does not tell the server who you are.';
		else
			$tickets = supportTicketsOf($nelDb, $writer['uid']);
	}
	catch (PDOException $e)
	{
		error_log('support tickets: ' . $e->getMessage());
		$message = 'The support tickets cannot be reached at the moment. Please try again later.';
	}
}

header('Content-Type: text/html; charset=utf-8');
// the answers hold tickets
header('Cache-Control: no-store');

echo '<html><head><title>Customer Support</title></head><body>';
echo '<h1>Customer Support..</h1>';
if ($message !== '')
	echo '<p><b>' . h($message) . '</b></p>';

if ($sent)
{
	echo '<h3>' . h($categories[$category][0]) . '</h3>';
	echo '<p>Your ticket was sent. The answer of the support staff will be shown here, under your tickets.</p>';
}
else if ($tickets !== null)
{
	echo '<h3>Your tickets</h3>';
	if (!$tickets)
		echo '<p>You have no tickets.</p>';
	foreach ($tickets as $ticket)
	{
		echo '<p><b>' . h(supportTicketCategoryName($ticket['category'])) . '</b>, ' . gmdate('Y-m-d H:i', (int)$ticket['at']) . ' UTC, ' . h($ticket['state']) . '</p>';
		echo '<p>' . nl2br(h($ticket['text'])) . '</p>';
		if ($ticket['answer'] !== '')
			echo '<p><b>Answer:</b><br>' . nl2br(h($ticket['answer'])) . '</p>';
		echo '<hr>';
	}
}
else if (($mode === 'category' || $mode === 'submit') && $category !== '')
{
	echo '<h3>' . h($categories[$category][0]) . '</h3>';
	echo '<p>' . h($categories[$category][1]) . '</p>';
	if ($nelDb)
	{
		echo '<form method="post" action="index.php?mode=submit">';
		echo '<input type="hidden" name="category" value="' . h($category) . '">';
		echo '<p>Describe your problem below :</p>';
		// the client sizes the box from cols alone, so it fits the default width of the support window
		echo '<textarea name="problem" rows="10" cols="18">' . h($text) . '</textarea>';
		echo '<p><input type="submit" value="Submit"></p>';
		echo '</form>';
	}
	else if ($broken)
		echo '<p>The support tickets cannot be reached at the moment. Please try again later. Nothing was sent or saved.</p>';
	else
		echo '<p>This shard does not take support tickets in the game. Nothing was sent or saved.</p>';
}
else
{
	// two columns, as in the 2005 window
	$keys = array_keys($categories);
	$half = (int)ceil(count($keys) / 2);
	echo '<p>Choose a category :</p>';
	echo '<table width="100%" cellpadding="4"><tr>';
	foreach (array(array_slice($keys, 0, $half), array_slice($keys, $half)) as $column)
	{
		echo '<td valign="top" width="50%">';
		foreach ($column as $key)
		{
			echo '<p><a href="index.php?mode=category&amp;category=' . h($key) . '">' . h($categories[$key][0]) . '</a><br>';
			echo h($categories[$key][1]) . '</p>';
		}
		echo '</td>';
	}
	echo '</tr></table>';
	if ($nelDb)
	{
		// a form, as the client sends the login with a form only
		echo '<form method="post" action="index.php?mode=mine"><p><input type="submit" value="Your tickets"></p></form>';
	}
}
if ($category !== '' || $mode === 'mine')
	echo '<p><a href="index.php?mode=load">Back to the categories</a></p>';

echo '</body></html>';
