<?php

/*
 * The support tickets of the players, kept in the NeL database (table
 * support_ticket, nel_00010.sql). The Customer Support window of the game
 * writes them (ticket_system/index.php) and the staff reads them in the
 * account tool (account/tickets.php).
 *
 * A ticket can name other players: only its writer and the staff may see it.
 *
 * Functions only, on PDO connections to the NeL and ring databases.
 */

// An account can write 5 tickets in an hour and 15 in a day.
define('SUPPORT_TICKET_PER_HOUR', 5);
define('SUPPORT_TICKET_PER_DAY', 15);

// The longest text of a ticket and of an answer, in characters.
define('SUPPORT_TICKET_MAX_TEXT', 4000);

/**
 * The categories, with the texts that the support window had in 2005 ("the
 * game" for "SoR").
 */
function supportTicketCategories()
{
	return array(
		'suggestion' => array('Suggestion',
			"You have a suggestion to make regarding the game."),
		'name' => array('Name change',
			"You have found someone with a name you believe to be in violation of the Rules of Conduct. Please be specific on the offending name."),
		'world' => array('World design',
			"You found a problem with the world: a missing texture, a hole in the terrain, you are able to reach a seemingly restricted area, etc. Please be specific with the location."),
		'bug' => array('Bug',
			"You have discovered a bug in the game. Please provide as much information as possible. What were you doing when the bug happened? Where were you? If possible, what are the steps to recreating the bug? Any information you feel would help us discover the cause of the bug."),
		'harassment' => array('Harassment/Profanity',
			"Someone is violating the harassment section of the Rules of Conduct. Please be clear on the type of harassment."),
		'question' => array('Question',
			"You have a question regarding the game's game play."),
		'technical' => array('Technical Problem',
			"You have a problem running the game (e.g. sound, graphics, or connection)."),
		'quest' => array('Quest',
			"You have a problem with a mission: an NPC doesn't assign a mission to you, or there is a problem in one of the mission steps (e.g. it won't finish, or it won't go to the next step). Please be specific."),
		'exploit' => array('Exploit',
			"You have discovered a means of exploiting a bug for personal gain, or you wish to report someone for doing so. Please be specific on the type of exploit, and if possible how it was created."),
	);
}

function supportTicketCategoryName($category)
{
	$categories = supportTicketCategories();
	return isset($categories[$category]) ? $categories[$category][0] : $category;
}

/**
 * Whether this shard takes tickets: the support_tickets setting of the account
 * tool. Off unless it is set, as somebody has to read them.
 */
function supportTicketsEnabled($nelDb)
{
	$stmt = $nelDb->prepare('SELECT value FROM setting WHERE setting = :key');
	$stmt->execute(array(':key' => 'support_tickets'));
	return $stmt->fetchColumn() === '1';
}

/**
 * The account and the character that a form of the game comes from, or null.
 * It goes by the login cookie of the game, as the mail and forum pages
 * (webig) do: the cookie is the current one of an account that is logged in,
 * and the character is one of that account on that shard.
 */
function supportTicketWriter($ringDb, $post)
{
	foreach (array('shard', 'user_login', 'session_cookie') as $name) {
		if (!isset($post[$name]) || !is_string($post[$name]))
			return null;
	}
	// the client sends the cookie in quotes, the ring database has it without
	$cookie = trim($post['session_cookie'], "'");
	if (!preg_match('/^[0-9A-F]{8}\|[0-9A-F]{8}\|[0-9A-F]{8}$/D', $cookie) || !preg_match('/^[0-9]{1,9}$/D', $post['shard']))
		return null;
	$stmt = $ringDb->prepare("SELECT ring_users.user_id, characters.char_name FROM ring_users
		JOIN characters ON characters.user_id = ring_users.user_id
		WHERE ring_users.cookie = :cookie AND ring_users.current_status IN ('cs_logged', 'cs_online')
		AND characters.char_name = :name AND characters.home_mainland_session_id = :shard");
	$stmt->execute(array(':cookie' => $cookie, ':name' => $post['user_login'], ':shard' => (int)$post['shard']));
	$row = $stmt->fetch();
	if (!$row)
		return null;
	return array('uid' => (int)$row['user_id'], 'char_name' => $row['char_name'], 'shard_id' => (int)$post['shard']);
}

/**
 * What helps to follow a ticket, out of the information that the client adds
 * to its forms: where the character stands, the version, the system. The
 * address of the player is among the rest, which is not kept.
 */
function supportTicketDetails($post)
{
	// PHP writes the spaces in the names as underscores
	$names = array('UserPosition', 'ServerTick', 'Language', 'ClientVersion', 'PatchVersion',
		'OS', 'Processor', 'Memory', 'NeL3D', '3DCard');
	$details = '';
	foreach ($names as $name) {
		if (!isset($post[$name]) || !is_string($post[$name]))
			continue;
		$value = trim(substr($post[$name], 0, 200));
		if ($value !== '' && preg_match('/^[^\x00-\x1f\x7f]*$/Du', $value))
			$details .= $name . ': ' . $value . "\n";
	}
	return $details;
}

/**
 * The text of a ticket or an answer as it is stored, or null when it is not a
 * text or too long.
 */
function supportTicketText($text)
{
	if (!is_string($text))
		return null;
	$text = trim(str_replace(array("\r\n", "\r"), "\n", $text));
	if (!preg_match('/^[^\x00-\x08\x0b-\x1f\x7f]{0,' . SUPPORT_TICKET_MAX_TEXT . '}$/Du', $text))
		return null;
	return $text;
}

/**
 * Stores a ticket. Returns whether it was taken: an account that wrote too
 * many has to wait.
 */
function supportTicketCreate($nelDb, $writer, $category, $text, $details)
{
	$now = time();
	$stmt = $nelDb->prepare("INSERT INTO support_ticket (uid, char_name, shard_id, category, at, text, details, answer)
		VALUES (:uid, :name, :shard, :category, :at, :text, :details, '')");
	$stmt->execute(array(':uid' => $writer['uid'], ':name' => $writer['char_name'], ':shard' => $writer['shard_id'],
		':category' => $category, ':at' => $now, ':text' => $text, ':details' => $details));
	$id = (int)$nelDb->lastInsertId();

	// counted after it is written, so that forms sent together cannot all pass
	$stmt = $nelDb->prepare('SELECT COALESCE(SUM(at >= :hour), 0) AS hour, COUNT(*) AS day FROM support_ticket WHERE uid = :uid AND at >= :day');
	$stmt->execute(array(':uid' => $writer['uid'], ':hour' => $now - 3600, ':day' => $now - 86400));
	$count = $stmt->fetch();
	if ($count['hour'] > SUPPORT_TICKET_PER_HOUR || $count['day'] > SUPPORT_TICKET_PER_DAY) {
		$stmt = $nelDb->prepare('DELETE FROM support_ticket WHERE id = :id');
		$stmt->execute(array(':id' => $id));
		return false;
	}
	return true;
}

/** The last tickets of an account, the newest first. */
function supportTicketsOf($nelDb, $uid)
{
	$stmt = $nelDb->prepare('SELECT id, category, state, at, text, answer FROM support_ticket WHERE uid = :uid ORDER BY id DESC LIMIT 10');
	$stmt->execute(array(':uid' => (int)$uid));
	return $stmt->fetchAll();
}

/* end of file */
