<?php

// Account Management Tool - Home / Dashboard Page

// run through index.php only: opened directly, a page stops here
if (!defined('NEL_ACCOUNT_TOOL'))
	exit;

$pageTitle = t('page.home');
$uid = $_SESSION['account_uid'];

$domains = array();
$shards = array();
$permissions = array();
$userInfo = null;

try {
	$db = getNelDatabase();

	// Fetch user info
	$stmt = $db->prepare('SELECT UId, Login, Email, Privilege, GroupName, State FROM user WHERE UId = :uid');
	$stmt->execute(array(':uid' => $uid));
	$userInfo = $stmt->fetch();

	// Fetch all domains
	$stmt = $db->query('SELECT domain_id, domain_name, status, ring_db_name, web_host FROM domain ORDER BY domain_name');
	$domains = $stmt->fetchAll();

	// Fetch all shards
	$stmt = $db->query('SELECT ShardId, domain_id, Name, Online, State, NbPlayers, MOTD FROM shard ORDER BY Name');
	$shards = $stmt->fetchAll();

	// shard.Online in the nel database is kept by the old NeL login service only: a Ryzom shard
	// reports itself to its domain's ring database instead (shard.WSOnline, set by the welcome service)
	$ringOnline = array();
	foreach ($domains as $domain) {
		$ringDb = $domain['ring_db_name'];
		if (!preg_match('/^[A-Za-z0-9_]+$/', (string)$ringDb)) continue;
		try {
			foreach ($db->query('SELECT shard_id, WSOnline FROM `' . $ringDb . '`.shard') as $row) {
				$ringOnline[(int)$row['shard_id']] = (int)$row['WSOnline'];
			}
		} catch (PDOException $e) {
			// no ring database for this domain: keep the nel value
		}
	}
	foreach ($shards as &$shard) {
		if (isset($ringOnline[(int)$shard['ShardId']])) {
			$shard['Online'] = $ringOnline[(int)$shard['ShardId']];
		}
	}
	unset($shard);

	// Fetch user permissions
	$permissions = loadAccountPermissions($db, $uid);
} catch (PDOException $e) {
	$error = t('home.load_failed');
}

// Index shards by domain
$shardsByDomain = array();
foreach ($shards as $shard) {
	$did = $shard['domain_id'];
	if (!isset($shardsByDomain[$did])) {
		$shardsByDomain[$did] = array();
	}
	$shardsByDomain[$did][] = $shard;
}

// Index permissions by domain. On a shard, the account has what its row for
// all shards holds together with what its row for that shard holds
// (tools/shard_access.php): the access shown for the domain is that of the row
// for all shards, the access shown for a shard is the two together.
$permsByDomain = array();
foreach ($permissions as $perm) {
	$permsByDomain[$perm['DomainId']][] = $perm;
}

ob_start();
?>
<div class="container">
	<?php if ($error): ?>
		<div class="alert alert-error"><?php echo h($error); ?></div>
	<?php endif; ?>

	<?php if ($userInfo): ?>
	<div class="card">
		<h2><?php echo th('home.overview'); ?></h2>
		<div class="grid grid-3">
			<div>
				<div class="stat-label"><?php echo th('common.username'); ?></div>
				<div class="stat-value" style="font-size:1.1rem;"><?php echo h($userInfo['Login']); ?></div>
			</div>
			<div>
				<div class="stat-label"><?php echo th('common.email'); ?></div>
				<div style="color:#ecf0f1;"><?php echo h($userInfo['Email']); ?></div>
			</div>
			<div>
				<div class="stat-label"><?php echo th('common.status'); ?></div>
				<div>
					<?php if ($userInfo['State'] === 'Online'): ?>
						<span class="badge badge-green"><?php echo th('common.online'); ?></span>
					<?php else: ?>
						<span class="badge badge-gray"><?php echo th('common.offline'); ?></span>
					<?php endif; ?>
					<?php if ($userInfo['Privilege']):
						$privCodes = parsePrivileges($userInfo['Privilege']);
						foreach ($privCodes as $pc): ?>
							<span class="badge badge-blue" title="<?php echo h(tx('priv.' . $pc, privilegeLabel($pc))); ?>"><?php echo h($pc); ?></span>
						<?php endforeach;
					endif; ?>
				</div>
			</div>
		</div>
	</div>
	<?php endif; ?>

	<div class="card">
		<h2><?php echo th('home.permissions'); ?></h2>
		<?php if (empty($permissions)): ?>
			<div class="empty-state"><p><?php echo th('home.no_permissions'); ?></p></div>
		<?php else: ?>
			<table>
				<thead>
					<tr>
						<th><?php echo th('home.col_domain'); ?></th>
						<th><?php echo th('home.col_shard'); ?></th>
						<th><?php echo th('home.col_access'); ?></th>
					</tr>
				</thead>
				<tbody>
					<?php foreach ($permissions as $perm): ?>
					<tr>
						<td style="color:#ecf0f1;"><?php echo h($perm['domain_name'] ?: '#' . $perm['DomainId']); ?></td>
						<td>
							<?php if ($perm['ShardId'] > 0): ?>
								<?php
								$shardName = null;
								foreach ($shards as $s) {
									if ((int)$s['ShardId'] === (int)$perm['ShardId']) { $shardName = $s['Name']; break; }
								}
								?>
								<span style="color:#ecf0f1;"><?php echo h($shardName ?: '#' . $perm['ShardId']); ?></span>
							<?php elseif (nel_permission_is_all_shards($perm['ShardId'])): ?>
								<span class="badge badge-gray"><?php echo th('home.all_shards'); ?></span>
							<?php else: ?>
								<span class="badge badge-red"><?php echo th('home.unknown_shard', array('id' => (int)$perm['ShardId'])); ?></span>
							<?php endif; ?>
						</td>
						<?php if ($perm['ShardId'] > 0 || nel_permission_is_all_shards($perm['ShardId'])): ?>
						<td><span class="badge badge-green"><?php echo h($perm['AccessPrivilege']); ?></span></td>
						<?php else: ?>
						<td><span class="badge badge-gray"><?php echo h($perm['AccessPrivilege']); ?></span> <span style="color:#8899a6; font-size:0.85rem;"><?php echo th('home.gives_no_access'); ?></span></td>
						<?php endif; ?>
					</tr>
					<?php endforeach; ?>
				</tbody>
			</table>
		<?php endif; ?>
	</div>

	<div class="card">
		<h2><?php echo th('home.domains_shards'); ?></h2>
		<?php if (empty($domains)): ?>
			<div class="empty-state"><p><?php echo th('home.no_domains_configured'); ?></p></div>
		<?php else: ?>
			<?php foreach ($domains as $domain): ?>
				<?php
				$did = $domain['domain_id'];
				$domainPerms = isset($permsByDomain[$did]) ? $permsByDomain[$did] : array();
				$allShardsAccess = implode(',', nel_account_all_shards_access($domainPerms));
				$hasShardRows = false;
				foreach ($domainPerms as $perm) {
					if ($perm['ShardId'] > 0) { $hasShardRows = true; break; }
				}
				$domainShards = isset($shardsByDomain[$did]) ? $shardsByDomain[$did] : array();
				$statusBadge = 'badge-gray';
				$statusLabel = h($domain['status']);
				if ($domain['status'] === 'ds_open') { $statusBadge = 'badge-green'; $statusLabel = th('home.domain_open'); }
				elseif ($domain['status'] === 'ds_dev') { $statusBadge = 'badge-yellow'; $statusLabel = th('home.domain_dev'); }
				elseif ($domain['status'] === 'ds_restricted') { $statusBadge = 'badge-blue'; $statusLabel = th('home.domain_restricted'); }
				elseif ($domain['status'] === 'ds_close') { $statusBadge = 'badge-red'; $statusLabel = th('home.domain_close'); }
				?>
				<div style="margin-bottom: 1rem;">
					<div style="display:flex; align-items:center; gap:0.5rem; margin-bottom:0.5rem;">
						<strong style="color:#ecf0f1;"><?php echo h($domain['domain_name']); ?></strong>
						<span class="badge <?php echo $statusBadge; ?>"><?php echo $statusLabel; ?></span>
						<?php if ($allShardsAccess !== ''): ?>
							<span class="badge badge-green"><?php echo th('home.access', array('access' => $allShardsAccess)); ?></span>
						<?php elseif ($hasShardRows): ?>
							<span class="badge badge-gray"><?php echo th('home.access_by_shard'); ?></span>
						<?php else: ?>
							<span class="badge badge-red"><?php echo th('home.no_access'); ?></span>
						<?php endif; ?>
					</div>
					<?php if (!empty($domainShards)): ?>
					<table>
						<thead>
							<tr>
								<th><?php echo th('home.col_shard'); ?></th>
								<th><?php echo th('common.status'); ?></th>
								<th><?php echo th('home.col_players'); ?></th>
								<th><?php echo th('home.col_your_access'); ?></th>
								<th><?php echo th('home.col_message'); ?></th>
							</tr>
						</thead>
						<tbody>
							<?php foreach ($domainShards as $shard): ?>
							<tr>
								<td><?php echo h($shard['Name']); ?></td>
								<td>
									<?php if ($shard['Online']): ?>
										<span class="badge badge-green"><?php echo th('common.online'); ?></span>
									<?php else: ?>
										<span class="badge badge-red"><?php echo th('common.offline'); ?></span>
									<?php endif; ?>
								</td>
								<td><?php echo (int)$shard['NbPlayers']; ?></td>
								<td><?php
									$shardAccess = implode(',', nel_account_shard_access($domainPerms, $shard['ShardId']));
									echo $shardAccess !== '' ? h($shardAccess) : '&mdash;';
								?></td>
								<td style="color:#8899a6; font-size:0.85rem;"><?php echo $shard['MOTD'] ? h($shard['MOTD']) : '&mdash;'; ?></td>
							</tr>
							<?php endforeach; ?>
						</tbody>
					</table>
					<?php else: ?>
						<p style="color:#8899a6; font-size:0.85rem;"><?php echo th('home.no_shards'); ?></p>
					<?php endif; ?>
				</div>
			<?php endforeach; ?>
		<?php endif; ?>
	</div>
</div>
<?php
$content = ob_get_clean();

/* end of file */
