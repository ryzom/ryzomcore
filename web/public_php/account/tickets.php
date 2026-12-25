<?php

// Account Management Tool - Support Tickets Page
// Requires a staff privilege (the admin_privileges setting): a ticket can name
// other players, and nobody but its writer and the staff may see it.

// run through index.php only: opened directly, a page stops here
if (!defined('NEL_ACCOUNT_TOOL'))
	exit;

require_once(dirname(dirname(__FILE__)) . '/tools/support_ticket.php');

$pageTitle = 'Support Tickets';
$uid = $_SESSION['account_uid'];
$perPage = 25;

$showClosed = isset($_GET['state']) && $_GET['state'] === 'closed';
$before = isset($_GET['before']) && is_string($_GET['before']) ? (int)$_GET['before'] : 0;
$ticketId = isset($_GET['id']) && is_string($_GET['id']) ? (int)$_GET['id'] : 0;

$tickets = array();
$more = false;
$ticket = null;
$answer = null; // a refused answer, to show it again

try {
	$db = getNelDatabase();

	if ($_SERVER['REQUEST_METHOD'] === 'POST' && csrfValidate() && $ticketId > 0) {
		if (isset($_POST['save_answer'])) {
			$text = supportTicketText(isset($_POST['answer']) ? $_POST['answer'] : null);
			if ($text === null) {
				$error = 'The answer was not saved: it can have ' . SUPPORT_TICKET_MAX_TEXT . ' characters at most.';
				$answer = isset($_POST['answer']) && is_string($_POST['answer']) ? $_POST['answer'] : '';
			} else {
				// saved together with the state that the button asks for
				$state = $_POST['save_answer'] === 'close' ? 'closed' : 'open';
				$stmt = $db->prepare('UPDATE support_ticket SET answer = :answer, answered_by = :by, answered_at = :at, state = :state WHERE id = :id');
				$stmt->execute(array(':answer' => $text, ':by' => (int)$uid, ':at' => time(), ':state' => $state, ':id' => $ticketId));
				$success = $state === 'closed' ? 'Saved, the ticket is closed.' : 'Saved, the ticket is open.';
			}
		} elseif (isset($_POST['delete_ticket'])) {
			$stmt = $db->prepare('DELETE FROM support_ticket WHERE id = :id');
			$stmt->execute(array(':id' => $ticketId));
			$success = 'Ticket ' . $ticketId . ' deleted.';
			$ticketId = 0;
		}
	}

	if ($ticketId > 0) {
		$stmt = $db->prepare('SELECT support_ticket.*, writer.Login AS writer_login, staff.Login AS staff_login FROM support_ticket
			LEFT JOIN user AS writer ON writer.UId = support_ticket.uid
			LEFT JOIN user AS staff ON staff.UId = support_ticket.answered_by
			WHERE support_ticket.id = :id');
		$stmt->execute(array(':id' => $ticketId));
		$ticket = $stmt->fetch();
		if (!$ticket) {
			$ticket = null;
			$error = 'There is no ticket ' . $ticketId . '.';
		}
	}
	if ($ticket === null) {
		$stmt = $db->prepare('SELECT support_ticket.id, support_ticket.char_name, support_ticket.shard_id, support_ticket.category,
			support_ticket.at, support_ticket.text, support_ticket.answered_at, support_ticket.uid, writer.Login AS writer_login FROM support_ticket
			LEFT JOIN user AS writer ON writer.UId = support_ticket.uid
			WHERE support_ticket.state = :state' . ($before > 0 ? ' AND support_ticket.id < :before' : '') . '
			ORDER BY support_ticket.id DESC LIMIT ' . ($perPage + 1));
		$params = array(':state' => $showClosed ? 'closed' : 'open');
		if ($before > 0)
			$params[':before'] = $before;
		$stmt->execute($params);
		$tickets = $stmt->fetchAll();
		$more = count($tickets) > $perPage;
		$tickets = array_slice($tickets, 0, $perPage);
	}
} catch (PDOException $e) {
	error_log('support tickets: ' . $e->getMessage());
	$error = 'Database error. Please try again later.'; // the mysql text quotes host, user and query
}

// The first line of a ticket, short enough for the list
function ticketSummary($text)
{
	$line = strtok($text, "\n");
	return preg_match('/^.{100}/us', (string)$line, $m) ? $m[0] . '...' : (string)$line;
}

$listState = $showClosed ? 'closed' : 'open';

ob_start();
?>
<div class="container">
	<?php if ($error): ?>
		<div class="alert alert-error"><?php echo h($error); ?></div>
	<?php endif; ?>
	<?php if ($success): ?>
		<div class="alert alert-success"><?php echo h($success); ?></div>
	<?php endif; ?>

	<?php if ($ticket !== null): ?>
	<div class="card">
		<h2>Ticket <?php echo (int)$ticket['id']; ?>: <?php echo h(supportTicketCategoryName($ticket['category'])); ?></h2>
		<table>
			<tr><th style="width:10rem;">Written by</th><td><?php echo h($ticket['char_name']); ?>, account
				<a href="index.php?page=admin&amp;uid=<?php echo (int)$ticket['uid']; ?>"><?php echo h($ticket['writer_login'] !== null ? $ticket['writer_login'] : $ticket['uid']); ?></a>, shard <?php echo (int)$ticket['shard_id']; ?></td></tr>
			<tr><th>Sent</th><td><?php echo h(gmdate('Y-m-d H:i', (int)$ticket['at'])); ?> UTC</td></tr>
			<tr><th>State</th><td><span class="badge <?php echo $ticket['state'] === 'open' ? 'badge-yellow' : 'badge-gray'; ?>"><?php echo h($ticket['state']); ?></span></td></tr>
			<tr><th>Text</th><td><?php echo nl2br(h($ticket['text'])); ?></td></tr>
			<tr><th>From the client, not checked</th><td style="font-size:0.8rem; color:#8899a6;"><?php echo nl2br(h($ticket['details'])); ?></td></tr>
			<?php if ((int)$ticket['answered_at'] > 0): ?>
			<tr><th>Last saved by</th><td><?php echo h($ticket['staff_login'] !== null ? $ticket['staff_login'] : $ticket['answered_by']); ?>, <?php echo h(gmdate('Y-m-d H:i', (int)$ticket['answered_at'])); ?> UTC</td></tr>
			<?php endif; ?>
		</table>
	</div>
	<div class="card">
		<h2>Answer</h2>
		<form method="post" action="index.php?page=tickets&amp;state=<?php echo $listState; ?>&amp;id=<?php echo (int)$ticket['id']; ?>">
			<?php echo csrfField(); ?>
			<div class="form-group">
				<label for="answer">The writer reads this in the support window of the game, under "Your tickets".</label>
				<textarea id="answer" name="answer" rows="8"><?php echo h($answer !== null ? $answer : $ticket['answer']); ?></textarea>
			</div>
			<button type="submit" name="save_answer" value="close" class="btn btn-sm btn-secondary">Save and close</button>
			<button type="submit" name="save_answer" value="open" class="btn btn-sm btn-secondary">Save and keep open</button>
			<button type="submit" name="delete_ticket" value="1" class="btn btn-sm btn-danger" onclick="return confirm('Delete this ticket?');">Delete</button>
		</form>
	</div>
	<p><a href="index.php?page=tickets&amp;state=<?php echo $listState; ?>">Back to the tickets</a></p>
	<?php else: ?>
	<div class="card">
		<h2><?php echo $showClosed ? 'Closed Tickets' : 'Open Tickets'; ?></h2>
		<p style="margin-bottom:1rem;">
			<?php if ($showClosed): ?><a href="index.php?page=tickets">Open tickets</a><?php else: ?><a href="index.php?page=tickets&amp;state=closed">Closed tickets</a><?php endif; ?>
		</p>
		<?php if (empty($tickets)): ?>
			<div class="empty-state"><p>No tickets.</p></div>
		<?php else: ?>
		<table>
			<thead><tr><th>Ticket</th><th>Sent (UTC)</th><th>Category</th><th>Character</th><th>Account</th><th>Text</th></tr></thead>
			<tbody>
			<?php foreach ($tickets as $t): ?>
				<tr>
					<td><a href="index.php?page=tickets&amp;state=<?php echo $listState; ?>&amp;id=<?php echo (int)$t['id']; ?>"><?php echo (int)$t['id']; ?></a></td>
					<td><?php echo h(gmdate('Y-m-d H:i', (int)$t['at'])); ?></td>
					<td><?php echo h(supportTicketCategoryName($t['category'])); ?></td>
					<td><?php echo h($t['char_name']); ?></td>
					<td><?php echo h($t['writer_login'] !== null ? $t['writer_login'] : $t['uid']); ?></td>
					<td><?php echo h(ticketSummary($t['text'])); ?><?php if ((int)$t['answered_at'] > 0): ?> <span class="badge badge-blue">answered</span><?php endif; ?></td>
				</tr>
			<?php endforeach; ?>
			</tbody>
		</table>
		<?php if ($more): $last = end($tickets); ?>
			<p style="margin-top:1rem;"><a href="index.php?page=tickets&amp;state=<?php echo $listState; ?>&amp;before=<?php echo (int)$last['id']; ?>">Older tickets</a></p>
		<?php endif; ?>
		<?php endif; ?>
	</div>
	<?php endif; ?>
</div>
<?php
$content = ob_get_clean();

/* end of file */
