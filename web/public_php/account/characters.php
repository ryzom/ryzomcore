<?php

// Account Management Tool - Characters Page

// run through index.php only: opened directly, a page stops here
if (!defined('NEL_ACCOUNT_TOOL'))
	exit;

$pageTitle = t('page.characters');
$uid = $_SESSION['account_uid'];

$charactersByDomain = array();

try {
	$db = getNelDatabase();

	// Get all domains the user has access to, each once: an account can
	// have more than one permission row for a domain
	$stmt = $db->prepare('SELECT DISTINCT d.domain_id, d.domain_name, d.ring_db_name FROM permission p JOIN domain d ON p.DomainId = d.domain_id WHERE p.UId = :uid');
	$stmt->execute(array(':uid' => $uid));
	$userDomains = $stmt->fetchAll();

	// For each domain, query the ring database for the user's characters
	foreach ($userDomains as $domain) {
		if (empty($domain['ring_db_name']) || !isSafeDatabaseName($domain['ring_db_name'])) {
			continue;
		}
		try {
			$ringDb = getRingDatabase($domain['ring_db_name']);

			// Get ring user info
			$stmt = $ringDb->prepare('SELECT user_id, user_name, current_status, current_activity, current_session FROM ring_users WHERE user_id = :uid');
			$stmt->execute(array(':uid' => $uid));
			$ringUser = $stmt->fetch();

			// Get characters for this user
			$stmt = $ringDb->prepare('SELECT char_id, char_name, race, civilisation, cult, current_session, ring_access, creation_date FROM characters WHERE user_id = :uid ORDER BY char_name');
			$stmt->execute(array(':uid' => $uid));
			$characters = $stmt->fetchAll();

			$charactersByDomain[] = array(
				'domain' => $domain,
				'ring_user' => $ringUser,
				'characters' => $characters,
			);
		} catch (PDOException $e) {
			$charactersByDomain[] = array(
				'domain' => $domain,
				'ring_user' => null,
				'characters' => array(),
				'error' => t('characters.ring_db_failed'),
			);
		}
	}
} catch (PDOException $e) {
	$error = t('characters.load_failed');
}

ob_start();
?>
<div class="container">
	<?php if ($error): ?>
		<div class="alert alert-error"><?php echo h($error); ?></div>
	<?php endif; ?>

	<?php if (empty($charactersByDomain)): ?>
		<div class="card">
			<h2><?php echo th('nav.characters'); ?></h2>
			<div class="empty-state">
				<p><?php echo th('common.no_domains'); ?></p>
				<p><?php echo th('characters.no_domains_hint'); ?></p>
			</div>
		</div>
	<?php else: ?>
		<?php foreach ($charactersByDomain as $entry): ?>
			<div class="card">
				<h2><?php echo th('characters.heading', array('domain' => $entry['domain']['domain_name'])); ?></h2>
				<?php if (isset($entry['error'])): ?>
					<div class="alert alert-error"><?php echo h($entry['error']); ?></div>
				<?php else: ?>
					<?php if ($entry['ring_user']): ?>
						<div style="margin-bottom: 1rem; display:flex; gap: 1rem; flex-wrap: wrap;">
							<div>
								<span class="stat-label"><?php echo th('characters.ring_user'); ?></span>
								<span style="color:#ecf0f1; margin-left:0.25rem;"><?php echo h($entry['ring_user']['user_name']); ?></span>
							</div>
							<div>
								<span class="stat-label"><?php echo th('common.status'); ?></span>
								<?php
								$st = $entry['ring_user']['current_status'];
								if ($st === 'cs_online') echo '<span class="badge badge-green">' . th('common.online') . '</span>';
								elseif ($st === 'cs_logged') echo '<span class="badge badge-yellow">' . th('characters.logged_in') . '</span>';
								else echo '<span class="badge badge-gray">' . th('common.offline') . '</span>';
								?>
							</div>
							<?php if ($entry['ring_user']['current_activity'] && $entry['ring_user']['current_activity'] !== 'ca_none'): ?>
							<div>
								<span class="stat-label"><?php echo th('characters.activity'); ?></span>
								<?php
								$act = $entry['ring_user']['current_activity'];
								if ($act === 'ca_play') echo '<span class="badge badge-green">' . th('characters.playing') . '</span>';
								elseif ($act === 'ca_edit') echo '<span class="badge badge-blue">' . th('characters.editing') . '</span>';
								elseif ($act === 'ca_anim') echo '<span class="badge badge-yellow">' . th('characters.animating') . '</span>';
								else echo '<span class="badge badge-gray">' . h($act) . '</span>';
								?>
							</div>
							<?php endif; ?>
						</div>
					<?php endif; ?>

					<?php if (empty($entry['characters'])): ?>
						<div class="empty-state">
							<p><?php echo th('characters.none_found'); ?></p>
						</div>
					<?php else: ?>
						<table>
							<thead>
								<tr>
									<th><?php echo th('characters.col_name'); ?></th>
									<th><?php echo th('characters.col_race'); ?></th>
									<th><?php echo th('characters.col_civilisation'); ?></th>
									<th><?php echo th('characters.col_cult'); ?></th>
									<th><?php echo th('characters.col_ring_access'); ?></th>
									<th><?php echo th('characters.col_created'); ?></th>
								</tr>
							</thead>
							<tbody>
								<?php foreach ($entry['characters'] as $char): ?>
								<tr>
									<td style="color:#ecf0f1; font-weight:600;"><?php echo h($char['char_name']); ?></td>
									<td><?php echo $char['race'] ? h($char['race']) : '&mdash;'; ?></td>
									<td><?php echo $char['civilisation'] ? h($char['civilisation']) : '&mdash;'; ?></td>
									<td><?php echo $char['cult'] ? h($char['cult']) : '&mdash;'; ?></td>
									<td>
										<?php if ($char['ring_access']): ?>
											<span class="badge badge-blue"><?php echo h($char['ring_access']); ?></span>
										<?php else: ?>
											<span class="badge badge-gray"><?php echo th('characters.no_ring_access'); ?></span>
										<?php endif; ?>
									</td>
									<td style="color:#8899a6; font-size:0.85rem;"><?php echo $char['creation_date'] ? h($char['creation_date']) : '&mdash;'; ?></td>
								</tr>
								<?php endforeach; ?>
							</tbody>
						</table>
					<?php endif; ?>
				<?php endif; ?>
			</div>
		<?php endforeach; ?>
	<?php endif; ?>
</div>
<?php
$content = ob_get_clean();

/* end of file */
