<?php

// Account Management Tool - Admin Page
// Requires :DEV:, :SGM:, or :GM: privilege
//
// FIXME: this page manages accounts, privileges and per-domain permissions,
// but nothing here creates or wires a domain or a shard. Those rows are still
// written by hand or by private_php/setup/sql/configure_shard_dev.sql:
//   - nel.domain      login_address, session_manager_address, ring_db_name,
//                     web_host, patch_urls (the admin tool can only flip
//                     status, see functions_tool_administration.php)
//   - nel.shard       the row join_shard.php lists, carrying FixedSessionId
//   - ring sessions   one st_mainland row per shard, session_id =
//                     FixedSessionId, or the session manager refuses the join
//                     with "not registered as a mainland session"
// The ring `shard` row is the exception: the shard unifier creates it itself
// when a welcome service registers (nelns creates both shard and domain).

// run through index.php only: opened directly, a page stops here
if (!defined('NEL_ACCOUNT_TOOL'))
	exit;

$pageTitle = 'Admin';
$uid = $_SESSION['account_uid'];
$myPrivilege = isset($_SESSION['account_privilege']) ? $_SESSION['account_privilege'] : '';
$myRank = highestPrivRank($myPrivilege);

$users = array();
$editUser = null;
$editPerms = array();
$domains = array();
$shards = array();
$searchQuery = isset($_GET['q']) && is_string($_GET['q']) ? trim($_GET['q']) : '';
$editUid = isset($_GET['uid']) ? (int)$_GET['uid'] : 0;

$editCanManage = false;
$invites = array();
$inviteExtras = array();
// the account made by the Add User form, shown once with its generated password
$createdAccount = null;

// The members of the SET column permission.AccessPrivilege, in its order. A
// row may hold several: the login script admits the account when its rows give
// it, on a shard of the domain, the one that matches the domain status (OPEN
// for ds_open, and so on; the rule is in tools/shard_access.php).
$accessPrivilegeMembers = nel_access_privilege_members();

try {
	$db = getNelDatabase();

	// Fetch domains and shards for reference
	$stmt = $db->query('SELECT domain_id, domain_name, status FROM domain ORDER BY domain_name');
	$domains = $stmt->fetchAll();

	$stmt = $db->query('SELECT ShardId, domain_id, Name FROM shard ORDER BY Name');
	$shards = $stmt->fetchAll();

	// Handle POST actions
	if ($_SERVER['REQUEST_METHOD'] === 'POST' && csrfValidate()) {
		if (isset($_POST['create_user'])) {
			$newLogin = isset($_POST['new_login']) && is_string($_POST['new_login']) ? trim($_POST['new_login']) : '';
			$newEmail = isset($_POST['new_email']) && is_string($_POST['new_email']) ? trim($_POST['new_email']) : '';
			$newPassword = isset($_POST['new_password']) && is_string($_POST['new_password']) ? $_POST['new_password'] : '';
			$newPrivilegeInput = isset($_POST['new_privilege']) && is_string($_POST['new_privilege']) ? trim($_POST['new_privilege']) : '';
			// An empty password field means: make one up, and show it once below
			$generated = false;
			if ($newPassword === '') {
				$alphabet = 'ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789';
				$length = min(max(16, accountPasswordMinLength()), accountPasswordMaxLength());
				for ($i = 0; $i < $length; $i++) {
					$newPassword .= $alphabet[random_int(0, strlen($alphabet) - 1)];
				}
				$generated = true;
			}
			// Privileges as the edit form takes them: known codes only, and never
			// at or above the rank of the admin who creates the account
			$newCodes = array();
			$refusedCodes = array();
			if ($newPrivilegeInput !== '') {
				foreach (parsePrivileges($newPrivilegeInput) as $code) {
					$up = strtoupper($code);
					if (!in_array($up, knownPrivilegeCodes(), true)) {
						$refusedCodes[] = $code;
					} elseif (privRank($up) >= $myRank) {
						$refusedCodes[] = $code . ' (rank too high)';
					} elseif (!in_array($up, $newCodes, true)) {
						$newCodes[] = $up;
					}
				}
			}
			if (!empty($refusedCodes)) {
				$error = 'Account not created. Privilege codes refused: ' . implode(', ', $refusedCodes);
			} else {
				$newPrivilege = !empty($newCodes) ? ':' . implode(':', $newCodes) . ':' : '';
				// The same domain access as a self-registered account
				$accessSetting = getSetting('default_access_domains', 'ds_open');
				$created = accountCreate($db, $newLogin, $newEmail, $newPassword, $newPassword,
					$newPrivilege, explode(',', $accessSetting));
				if ($created['error'] !== '') {
					$error = 'Account not created: ' . $created['error'];
				} else {
					$createdAccount = array(
						'uid' => (int)$created['uid'],
						'login' => $newLogin,
						'password' => $generated ? $newPassword : '',
					);
					$success = 'Account ' . $newLogin . ' created.';
				}
			}
		}
		if (isset($_POST['withdraw_invite'])) {
			$success = inviteWithdraw($db, isset($_POST['invite_id']) ? (int)$_POST['invite_id'] : 0)
				? 'Invite withdrawn.' : '';
			if ($success === '') {
				$error = 'That invite cannot be withdrawn: unknown, used, expired or already withdrawn.';
			}
		}
		if (isset($_POST['grant_invites'])) {
			$grantLogin = isset($_POST['grant_login']) && is_string($_POST['grant_login']) ? trim($_POST['grant_login']) : '';
			$grantExtra = isset($_POST['grant_extra']) && is_string($_POST['grant_extra']) ? trim($_POST['grant_extra']) : '';
			$stmt = $db->prepare('SELECT UId FROM user WHERE Login = :login');
			$stmt->execute(array(':login' => $grantLogin));
			$grantUid = $stmt->fetchColumn();
			if ($grantUid === false) {
				$error = 'Unknown username.';
			} elseif (!ctype_digit($grantExtra) || (int)$grantExtra > 1000) {
				$error = 'Extra invites must be a whole number from 0 to 1000.';
			} else {
				$stmt = $db->prepare('INSERT INTO invite_extra (uid, extra) VALUES (:uid, :extra) ON DUPLICATE KEY UPDATE extra = :extra2');
				$stmt->execute(array(':uid' => (int)$grantUid, ':extra' => (int)$grantExtra, ':extra2' => (int)$grantExtra));
				$success = $grantLogin . ' now has ' . (int)$grantExtra . ' extra invite(s).';
			}
		}
		if (isset($_POST['impersonate'])) {
			$targetUid = (int)$_POST['target_uid'];
			if ($targetUid === (int)$uid) {
				$error = 'You are already this user.';
			} else {
				$stmt = $db->prepare('SELECT UId, Login, Email, Privilege FROM user WHERE UId = :uid');
				$stmt->execute(array(':uid' => $targetUid));
				$targetUser = $stmt->fetch();
				if ($targetUser && startImpersonation($targetUser)) {
					// Fresh session id after switching identity so the prior
					// admin session cookie cannot be replayed as the target.
					accountRegenerateSession();
					header('Location: index.php?page=home');
					exit;
				} else {
					$error = 'Cannot view as this user (equal or higher privileges).';
				}
			}
		}
		if (isset($_POST['save_privileges'])) {
			$targetUid = (int)$_POST['target_uid'];
			// Check privilege hierarchy: load target's current privileges first
			$stmt = $db->prepare('SELECT Privilege FROM user WHERE UId = :uid');
			$stmt->execute(array(':uid' => $targetUid));
			$targetRow = $stmt->fetch();
			if (!$targetRow || !canEditUser($targetRow['Privilege'])) {
				$error = 'You cannot edit this user: unknown account, or equal or higher privileges.';
				$editUid = $targetUid;
			} else {
			$newPrivilege = isset($_POST['privilege']) ? trim($_POST['privilege']) : '';
			// Validate: known codes only, and never at or above the editor's rank
			$validCodes = array();
			$invalidCodes = array();
			if ($newPrivilege !== '') {
				foreach (parsePrivileges($newPrivilege) as $code) {
					$up = strtoupper($code);
					if (!in_array($up, knownPrivilegeCodes(), true)) {
						$invalidCodes[] = $code;
					} elseif (privRank($up) >= $myRank) {
						$invalidCodes[] = $code . ' (rank too high)';
					} else {
						if (!in_array($up, $validCodes, true)) {
							$validCodes[] = $up;
						}
					}
				}
				if (!empty($invalidCodes)) {
					$error = 'Codes not applied: ' . implode(', ', $invalidCodes);
				}
			}
			// Refuse assigning privileges to yourself through the form by
			// target_uid confusion (UI already doesn't offer it, but POST is
			// free-form).
			if ($targetUid === (int)$uid) {
				$error = 'You cannot edit your own privileges here.';
			} else {
				$newPrivilege = !empty($validCodes) ? ':' . implode(':', $validCodes) . ':' : '';
				$stmt = $db->prepare('UPDATE user SET Privilege = :priv WHERE UId = :uid');
				$stmt->execute(array(':priv' => $newPrivilege, ':uid' => $targetUid));
				$success = 'Privileges updated.' . ($error ? ' ' . $error : '');
				$error = '';
			}
			$editUid = $targetUid;
			}
		}
		if (isset($_POST['add_permission'])) {
			$targetUid = (int)$_POST['target_uid'];
			// Check privilege hierarchy
			$stmt = $db->prepare('SELECT Privilege FROM user WHERE UId = :uid');
			$stmt->execute(array(':uid' => $targetUid));
			$targetRow = $stmt->fetch();
			if (!$targetRow || !canEditUser($targetRow['Privilege'])) {
				$error = 'You cannot edit this user: unknown account, or equal or higher privileges.';
			} else {
			$domainId = (int)$_POST['domain_id'];
			$shardId = (int)$_POST['shard_id'];
			// One or more members, each a known one: an unknown value is
			// refused, not dropped or replaced.
			$submittedAccess = isset($_POST['access_privilege']) ? $_POST['access_privilege'] : array();
			if (!is_array($submittedAccess)) {
				$submittedAccess = array($submittedAccess);
			}
			$accessOk = !empty($submittedAccess);
			foreach ($submittedAccess as $member) {
				if (!is_string($member) || !in_array($member, $accessPrivilegeMembers, true)) {
					$accessOk = false;
				}
			}
			// each member once, in the order of the SET
			$accessPriv = $accessOk ? implode(',', array_values(array_intersect($accessPrivilegeMembers, $submittedAccess))) : '';
			// Domain must exist. "All Shards" is a row that names no shard
			// (-1, and the 0 this form used to send); a shard must exist and
			// be a shard of that domain. An id below -1 is neither: the row
			// of such an id can only be removed.
			$domainOk = false;
			foreach ($domains as $d) {
				if ((int)$d['domain_id'] === $domainId) {
					$domainOk = true;
					break;
				}
			}
			$allShards = nel_permission_is_all_shards($shardId);
			$shardOk = $allShards;
			if (!$shardOk) {
				foreach ($shards as $s) {
					if ((int)$s['ShardId'] === $shardId && (int)$s['domain_id'] === $domainId) {
						$shardOk = true;
						break;
					}
				}
			}
			if (!$accessOk) {
				$error = 'Choose one or more of ' . implode(', ', $accessPrivilegeMembers) . ' for the access.';
			} elseif (!$domainOk || !$shardOk) {
				$error = 'Unknown domain or shard, or the shard is not one of that domain.';
			} elseif ($allShards) {
				// one row per domain, with ShardId -1, whatever was there
				setDomainPermission($db, $targetUid, $domainId, $accessPriv);
				$success = 'Permission saved.';
			} else {
				// Check if permission already exists
				$stmt = $db->prepare('SELECT COUNT(*) as cnt FROM permission WHERE UId = :uid AND DomainId = :did AND ShardId = :sid');
				$stmt->execute(array(':uid' => $targetUid, ':did' => $domainId, ':sid' => $shardId));
				$row = $stmt->fetch();
				if ($row['cnt'] > 0) {
					$stmt = $db->prepare('UPDATE permission SET AccessPrivilege = :priv WHERE UId = :uid AND DomainId = :did AND ShardId = :sid');
					$stmt->execute(array(':priv' => $accessPriv, ':uid' => $targetUid, ':did' => $domainId, ':sid' => $shardId));
				} else {
					$stmt = $db->prepare('INSERT INTO permission (UId, DomainId, ShardId, AccessPrivilege) VALUES (:uid, :did, :sid, :priv)');
					$stmt->execute(array(':uid' => $targetUid, ':did' => $domainId, ':sid' => $shardId, ':priv' => $accessPriv));
				}
				$success = 'Permission saved.';
			}
			}
			$editUid = $targetUid;
		}
		if (isset($_POST['remove_permission'])) {
			$targetUid = (int)$_POST['target_uid'];
			// Check privilege hierarchy
			$stmt = $db->prepare('SELECT Privilege FROM user WHERE UId = :uid');
			$stmt->execute(array(':uid' => $targetUid));
			$targetRow = $stmt->fetch();
			if (!$targetRow || !canEditUser($targetRow['Privilege'])) {
				$error = 'You cannot edit this user: unknown account, or equal or higher privileges.';
			} else {
			$domainId = (int)$_POST['domain_id'];
			$shardId = (int)$_POST['shard_id'];
			if (nel_permission_is_all_shards($shardId)) {
				// "All Shards": the -1 row, and a 0 row an earlier version
				// of this page may have left beside it
				removeDomainPermission($db, $targetUid, $domainId);
			} else {
				// the row of one shard, or a row whose id names no shard
				$stmt = $db->prepare('DELETE FROM permission WHERE UId = :uid AND DomainId = :did AND ShardId = :sid');
				$stmt->execute(array(':uid' => $targetUid, ':did' => $domainId, ':sid' => $shardId));
			}
			$success = 'Permission removed.';
			}
			$editUid = $targetUid;
		}
	}

	// If editing a user, load their details. Equal/higher rank accounts
	// are listed as "Manage" disabled; also refuse the detail view so a
	// lower-rank admin cannot read their email and privilege string.
	if ($editUid > 0) {
		$stmt = $db->prepare('SELECT UId, Login, Email, Privilege, GroupName, State, ExtendedPrivilege FROM user WHERE UId = :uid');
		$stmt->execute(array(':uid' => $editUid));
		$editUser = $stmt->fetch();

		if ($editUser) {
			$editCanManage = canEditUser($editUser['Privilege']);
			if (!$editCanManage) {
				$error = 'You cannot view this user: equal or higher privileges.';
				$editUser = null;
				$editUid = 0;
			} else {
				$editPerms = loadAccountPermissions($db, $editUid);
			}
		}
	}

	// Search or list users
	if ($searchQuery !== '') {
		// Escape SQL LIKE wildcard characters in search input
		$escapedQuery = str_replace(array('%', '_'), array('\\%', '\\_'), $searchQuery);
		$stmt = $db->prepare('SELECT UId, Login, Email, Privilege, State, (Login LIKE :q3) AS LoginMatch FROM user WHERE Login LIKE :q OR Email LIKE :q2 ORDER BY Login');
		$stmt->execute(array(':q' => '%' . $escapedQuery . '%', ':q2' => '%' . $escapedQuery . '%', ':q3' => '%' . $escapedQuery . '%'));
		// The list hides the e-mail of an account of equal or higher rank;
		// such an account found by its e-mail alone is left out as well, or a
		// growing search would spell that e-mail out. The 50 rows are counted
		// after that, so a left out account does not show as a missing row.
		$users = array();
		while (count($users) < 50 && ($row = $stmt->fetch())) {
			if ((int)$row['LoginMatch'] === 1 || canEditUser($row['Privilege'])) {
				$users[] = $row;
			}
		}
		$stmt->closeCursor();
	} elseif (!$editUser) {
		$stmt = $db->query('SELECT UId, Login, Email, Privilege, State FROM user ORDER BY UId LIMIT 50');
		$users = $stmt->fetchAll();
	}

	// Invites for the Invites card of the list view
	$stmt = $db->query('SELECT i.id, i.inviter_uid, i.created_at, i.expires_at, i.used_by_uid, i.withdrawn_at, inv.Login AS inviter_login, usr.Login AS used_login
		FROM invite i LEFT JOIN user inv ON inv.UId = i.inviter_uid LEFT JOIN user usr ON usr.UId = i.used_by_uid
		ORDER BY i.id DESC LIMIT 100');
	$invites = $stmt->fetchAll();
	$stmt = $db->query('SELECT e.extra, u.Login FROM invite_extra e JOIN user u ON u.UId = e.uid WHERE e.extra > 0 ORDER BY u.Login');
	$inviteExtras = $stmt->fetchAll();
} catch (PDOException $e) {
	$error = 'Database error. Please try again later.'; // the mysql text quotes host, user and query
}

ob_start();
?>
<div class="container">
	<?php if ($error): ?>
		<div class="alert alert-error"><?php echo h($error); ?></div>
	<?php endif; ?>
	<?php if ($success): ?>
		<div class="alert alert-success"><?php echo h($success); ?></div>
	<?php endif; ?>

	<?php if ($editUser): ?>
	<!-- Edit User View -->
	<div style="margin-bottom: 1rem;">
		<a href="index.php?page=admin">&larr; Back to user list</a>
	</div>

	<div class="card">
		<h2>User: <?php echo h($editUser['Login']); ?></h2>
		<div class="grid grid-3">
			<div>
				<div class="stat-label">User ID</div>
				<div style="color:#ecf0f1;"><?php echo (int)$editUser['UId']; ?></div>
			</div>
			<div>
				<div class="stat-label">Email</div>
				<div style="color:#ecf0f1;"><?php echo h($editUser['Email']); ?></div>
			</div>
			<div>
				<div class="stat-label">Status</div>
				<div>
					<?php if ($editUser['State'] === 'Online'): ?>
						<span class="badge badge-green">Online</span>
					<?php else: ?>
						<span class="badge badge-gray">Offline</span>
					<?php endif; ?>
				</div>
			</div>
		</div>
		<?php if ($editCanManage): ?>
		<div style="margin-top:1rem;">
			<form method="post" action="index.php?page=admin&amp;uid=<?php echo (int)$editUser['UId']; ?>" style="display:inline;">
				<?php echo csrfField(); ?>
				<input type="hidden" name="target_uid" value="<?php echo (int)$editUser['UId']; ?>">
				<button type="submit" name="impersonate" class="btn btn-sm" style="background:#7d6608; color:#f9e79f;">View as User</button>
			</form>
		</div>
		<?php endif; ?>
	</div>

	<div class="card">
		<h2>Privileges</h2>
		<?php
		$currentPrivs = parsePrivileges($editUser['Privilege']);
		if (!empty($currentPrivs)): ?>
			<div style="margin-bottom:0.75rem;">
				<?php foreach ($currentPrivs as $pc): ?>
					<span class="badge badge-blue" title="<?php echo h(privilegeLabel($pc)); ?>"><?php echo h($pc); ?></span>
				<?php endforeach; ?>
			</div>
		<?php else: ?>
			<p style="color:#8899a6; font-size:0.85rem; margin-bottom:0.75rem;">No privileges assigned.</p>
		<?php endif; ?>
		<?php if ($editCanManage): ?>
		<p style="font-size:0.85rem; color:#8899a6; margin-bottom:0.75rem;">
			Privileges are colon-delimited, e.g. <code style="color:#5dade2;">:DEV:GM:</code>.
			Known codes: DEV, SGM, GM, VG, SG, G, EM, EG, CM, OBSERVER, PR.
			You can only assign privileges below your own rank.
		</p>
		<form method="post" action="index.php?page=admin&amp;uid=<?php echo (int)$editUser['UId']; ?>">
			<?php echo csrfField(); ?>
			<input type="hidden" name="target_uid" value="<?php echo (int)$editUser['UId']; ?>">
			<div class="form-inline">
				<div class="form-group" style="flex:1;">
					<input type="text" name="privilege" value="<?php echo h($editUser['Privilege']); ?>"
						placeholder=":DEV:GM:">
				</div>
				<button type="submit" name="save_privileges" class="btn btn-primary btn-sm">Save Privileges</button>
			</div>
		</form>
		<?php else: ?>
		<p style="font-size:0.85rem; color:#f5b7b1;">This user has equal or higher privileges. You cannot edit their privileges.</p>
		<?php endif; ?>
	</div>

	<div class="card">
		<h2>Domain &amp; Shard Permissions</h2>
		<?php if (!empty($editPerms)): ?>
			<table>
				<thead>
					<tr>
						<th>Domain</th>
						<th>Shard</th>
						<th>Access</th>
						<?php if ($editCanManage): ?><th></th><?php endif; ?>
					</tr>
				</thead>
				<tbody>
					<?php foreach ($editPerms as $perm): ?>
					<tr>
						<td style="color:#ecf0f1;"><?php echo h($perm['domain_name'] ?: '#' . $perm['DomainId']); ?></td>
						<td>
							<?php if ($perm['ShardId'] > 0):
								$shardName = null;
								foreach ($shards as $s) {
									if ((int)$s['ShardId'] === (int)$perm['ShardId']) { $shardName = $s['Name']; break; }
								}
							?>
								<span style="color:#ecf0f1;"><?php echo h($shardName ?: '#' . $perm['ShardId']); ?></span>
							<?php elseif (nel_permission_is_all_shards($perm['ShardId'])): ?>
								<span class="badge badge-gray">All Shards</span>
							<?php else: ?>
								<span class="badge badge-red">unknown shard id <?php echo (int)$perm['ShardId']; ?></span>
							<?php endif; ?>
						</td>
						<td>
							<?php if ($perm['ShardId'] <= 0 && !nel_permission_is_all_shards($perm['ShardId'])): ?>
							<span style="color:#8899a6; font-size:0.85rem;"><?php echo h($perm['AccessPrivilege']); ?> (this row names no shard and gives no access: remove it)</span>
							<?php elseif ($editCanManage):
								$permMembers = explode(',', (string)$perm['AccessPrivilege']);
							?>
							<form method="post" action="index.php?page=admin&amp;uid=<?php echo (int)$editUser['UId']; ?>" style="display:inline-flex; align-items:center; gap:0.75rem; flex-wrap:wrap;">
								<?php echo csrfField(); ?>
								<input type="hidden" name="target_uid" value="<?php echo (int)$editUser['UId']; ?>">
								<input type="hidden" name="domain_id" value="<?php echo (int)$perm['DomainId']; ?>">
								<input type="hidden" name="shard_id" value="<?php echo (int)$perm['ShardId']; ?>">
								<?php foreach ($accessPrivilegeMembers as $member): ?>
									<label style="display:inline-flex; align-items:center; gap:0.25rem; color:#ecf0f1; font-size:0.85rem;"><input type="checkbox" name="access_privilege[]" value="<?php echo h($member); ?>"<?php echo in_array($member, $permMembers, true) ? ' checked' : ''; ?>> <?php echo h($member); ?></label>
								<?php endforeach; ?>
								<button type="submit" name="add_permission" class="btn btn-secondary btn-sm">Save</button>
							</form>
							<?php else: ?>
							<span class="badge badge-green"><?php echo h($perm['AccessPrivilege']); ?></span>
							<?php endif; ?>
						</td>
						<?php if ($editCanManage): ?>
						<td>
							<form method="post" action="index.php?page=admin&amp;uid=<?php echo (int)$editUser['UId']; ?>" style="display:inline;">
								<?php echo csrfField(); ?>
								<input type="hidden" name="target_uid" value="<?php echo (int)$editUser['UId']; ?>">
								<input type="hidden" name="domain_id" value="<?php echo (int)$perm['DomainId']; ?>">
								<input type="hidden" name="shard_id" value="<?php echo (int)$perm['ShardId']; ?>">
								<button type="submit" name="remove_permission" class="btn btn-danger btn-sm">Remove</button>
							</form>
						</td>
						<?php endif; ?>
					</tr>
					<?php endforeach; ?>
				</tbody>
			</table>
		<?php else: ?>
			<p style="color:#8899a6; font-size:0.85rem; margin-bottom:0.75rem;">No permissions assigned.</p>
		<?php endif; ?>

		<?php if ($editCanManage): ?>
		<div style="margin-top:1rem; padding-top:1rem; border-top:1px solid #2c3e50;">
			<h3 style="font-size:0.9rem; color:#ecf0f1; margin-bottom:0.5rem;">Add Permission</h3>
			<p style="font-size:0.85rem; color:#8899a6; margin-bottom:0.75rem;">
				The login needs the access that matches the domain status: OPEN while it is open, DEV while it is in development, RESTRICTED while it is restricted.
				A row can hold several. Adding a row for a domain and shard that already have one replaces its access.
				On a shard, an account has what its row for all shards holds together with what its row for that shard holds: either row can give the access, and a row for one shard gives nothing on the other shards.
				Each shard asks for the access that matches its own level, so an account with rows for single shards only is never sent to another shard, and a shard for a team is kept to it by giving the shard a level that the other accounts do not hold on it.
				An account meant for a restricted shard of an open domain needs both in the row of that shard: OPEN for the login, RESTRICTED for the shard.
			</p>
			<form method="post" action="index.php?page=admin&amp;uid=<?php echo (int)$editUser['UId']; ?>">
				<?php echo csrfField(); ?>
				<input type="hidden" name="target_uid" value="<?php echo (int)$editUser['UId']; ?>">
				<div class="form-inline">
					<div class="form-group">
						<label>Domain</label>
						<select name="domain_id" id="permission_domain">
							<?php foreach ($domains as $d): ?>
								<option value="<?php echo (int)$d['domain_id']; ?>"><?php echo h($d['domain_name']); ?></option>
							<?php endforeach; ?>
						</select>
					</div>
					<div class="form-group">
						<label>Shard</label>
						<select name="shard_id" id="permission_shard">
							<option value="-1">All Shards</option>
							<?php foreach ($shards as $s): ?>
								<option value="<?php echo (int)$s['ShardId']; ?>" data-domain="<?php echo (int)$s['domain_id']; ?>"><?php echo h($s['Name']); ?></option>
							<?php endforeach; ?>
						</select>
					</div>
					<div class="form-group">
						<label>Access</label>
						<div style="display:flex; gap:0.75rem; padding:0.5rem 0;">
							<?php foreach ($accessPrivilegeMembers as $member): ?>
								<label style="display:inline-flex; align-items:center; gap:0.25rem; margin-bottom:0; color:#ecf0f1;"><input type="checkbox" name="access_privilege[]" value="<?php echo h($member); ?>"<?php echo $member === 'OPEN' ? ' checked' : ''; ?>> <?php echo h($member); ?></label>
							<?php endforeach; ?>
						</div>
					</div>
					<button type="submit" name="add_permission" class="btn btn-primary btn-sm">Add</button>
				</div>
			</form>
			<script>
			// offer the shards of the chosen domain only; the server checks it again
			(function () {
				var domain = document.getElementById('permission_domain');
				var shard = document.getElementById('permission_shard');
				if (!domain || !shard) return;
				function showShardsOfDomain() {
					for (var i = 0; i < shard.options.length; i++) {
						var option = shard.options[i];
						var show = !option.hasAttribute('data-domain') || option.getAttribute('data-domain') === domain.value;
						option.hidden = !show;
						option.disabled = !show;
					}
					if (shard.options[shard.selectedIndex].disabled) shard.selectedIndex = 0;
				}
				domain.addEventListener('change', showShardsOfDomain);
				showShardsOfDomain();
			})();
			</script>
		</div>
		<?php endif; ?>
	</div>

	<?php else: ?>
	<!-- User List View -->
	<?php if ($createdAccount): ?>
	<div class="card">
		<h2>New Account</h2>
		<p>Username: <strong style="color:#ecf0f1;"><?php echo h($createdAccount['login']); ?></strong></p>
		<?php if ($createdAccount['password'] !== ''): ?>
			<p>Password: <code style="color:#ecf0f1; font-size:1.1em; user-select:all;"><?php echo h($createdAccount['password']); ?></code></p>
			<p style="color:#8899a6;">This password is shown only once. Send it to the player privately; they can change it under Settings.</p>
		<?php endif; ?>
		<a href="index.php?page=admin&amp;uid=<?php echo (int)$createdAccount['uid']; ?>" class="btn btn-secondary btn-sm">Manage</a>
	</div>
	<?php endif; ?>

	<div class="card">
		<h2>Add User</h2>
		<form method="post" action="index.php?page=admin" autocomplete="off">
			<?php echo csrfField(); ?>
			<div class="form-group">
				<label for="new_login">Username</label>
				<input type="text" id="new_login" name="new_login" required
					value="<?php echo !$createdAccount && isset($_POST['new_login']) && is_string($_POST['new_login']) ? h($_POST['new_login']) : ''; ?>">
			</div>
			<div class="form-group">
				<label for="new_email">Email</label>
				<input type="email" id="new_email" name="new_email" required
					value="<?php echo !$createdAccount && isset($_POST['new_email']) && is_string($_POST['new_email']) ? h($_POST['new_email']) : ''; ?>">
			</div>
			<div class="form-group">
				<label for="new_password">Password</label>
				<input type="text" id="new_password" name="new_password" autocomplete="new-password"
					placeholder="Leave empty to generate one">
			</div>
			<div class="form-group">
				<label for="new_privilege">Privileges</label>
				<input type="text" id="new_privilege" name="new_privilege"
					placeholder="Empty for a normal player, or a code such as :G: for a guide">
			</div>
			<button type="submit" name="create_user" value="1" class="btn btn-primary btn-sm">Create Account</button>
		</form>
	</div>

	<div class="card">
		<h2>Invites</h2>
		<p style="color:#8899a6; font-size:0.85rem; margin-bottom:0.75rem;">
			Every account can invite <?php echo (int)inviteLimitSetting(); ?> people (invite_limit on the Dev page), and those that are given invites here as many more.
		</p>
		<form method="post" action="index.php?page=admin" style="margin-bottom:1rem;">
			<?php echo csrfField(); ?>
			<div class="form-inline">
				<div class="form-group">
					<label for="grant_login">Username</label>
					<input type="text" id="grant_login" name="grant_login" required>
				</div>
				<div class="form-group">
					<label for="grant_extra">Extra invites (total)</label>
					<input type="text" id="grant_extra" name="grant_extra" value="1" required>
				</div>
				<button type="submit" name="grant_invites" value="1" class="btn btn-primary btn-sm">Set extra invites</button>
			</div>
		</form>
		<?php if (!empty($inviteExtras)): ?>
			<p style="font-size:0.85rem; margin-bottom:0.75rem;">Extra invites granted:
			<?php foreach ($inviteExtras as $x): ?>
				<span class="badge badge-blue"><?php echo h($x['Login']); ?> +<?php echo (int)$x['extra']; ?></span>
			<?php endforeach; ?></p>
		<?php endif; ?>
		<?php if (empty($invites)): ?>
			<div class="empty-state"><p>No invites yet.</p></div>
		<?php else: ?>
		<table>
			<thead><tr><th>Inviter</th><th>Created</th><th>Expires</th><th>Status</th><th>Invitee</th><th></th></tr></thead>
			<tbody>
			<?php foreach ($invites as $inv): $st = inviteStatus($inv); ?>
				<tr>
					<td style="color:#ecf0f1;"><?php echo $inv['inviter_login'] !== null ? h($inv['inviter_login']) : '#' . (int)$inv['inviter_uid']; ?></td>
					<td><?php echo h(gmdate('Y-m-d H:i', (int)$inv['created_at'])); ?> UTC</td>
					<td><?php echo h(gmdate('Y-m-d H:i', (int)$inv['expires_at'])); ?> UTC</td>
					<td><?php echo h($st); ?></td>
					<td><?php echo $st === 'used' ? h($inv['used_login'] !== null ? $inv['used_login'] : '(signing up)') : '&mdash;'; ?></td>
					<td>
						<?php if ($st === 'pending'): ?>
						<form method="post" action="index.php?page=admin" style="display:inline;">
							<?php echo csrfField(); ?>
							<input type="hidden" name="invite_id" value="<?php echo (int)$inv['id']; ?>">
							<button type="submit" name="withdraw_invite" value="1" class="btn btn-danger btn-sm">Withdraw</button>
						</form>
						<?php endif; ?>
					</td>
				</tr>
			<?php endforeach; ?>
			</tbody>
		</table>
		<?php endif; ?>
	</div>

	<div class="card">
		<h2>User Administration</h2>
		<form method="get" action="index.php">
			<input type="hidden" name="page" value="admin">
			<div class="form-inline">
				<div class="form-group" style="flex:1;">
					<input type="text" name="q" value="<?php echo h($searchQuery); ?>"
						placeholder="Search by username or email...">
				</div>
				<button type="submit" class="btn btn-primary btn-sm">Search</button>
				<?php if ($searchQuery !== ''): ?>
					<a href="index.php?page=admin" class="btn btn-secondary btn-sm">Clear</a>
				<?php endif; ?>
			</div>
		</form>
	</div>

	<div class="card">
		<h2><?php echo $searchQuery !== '' ? 'Search Results' : 'Users'; ?></h2>
		<?php if (empty($users)): ?>
			<div class="empty-state"><p>No users found.</p></div>
		<?php else: ?>
			<table>
				<thead>
					<tr>
						<th>ID</th>
						<th>Username</th>
						<th>Email</th>
						<th>Privileges</th>
						<th>Status</th>
						<th></th>
					</tr>
				</thead>
				<tbody>
					<?php foreach ($users as $u): ?>
					<tr>
						<td><?php echo (int)$u['UId']; ?></td>
						<td style="color:#ecf0f1;"><?php echo h($u['Login']); ?></td>
						<td><?php
							// Email and full privilege detail for equal/higher
							// rank peers is not for browsing: manage is already
							// blocked, so redact the list too.
							if (canEditUser($u['Privilege'])):
								echo h($u['Email']);
							else:
								echo '<span style="color:#8899a6;">&mdash;</span>';
							endif;
						?></td>
						<td>
							<?php
							if (canEditUser($u['Privilege'])):
								$privCodes = parsePrivileges($u['Privilege']);
								if (!empty($privCodes)):
									foreach ($privCodes as $pc): ?>
										<span class="badge badge-blue" title="<?php echo h(privilegeLabel($pc)); ?>"><?php echo h($pc); ?></span>
									<?php endforeach;
								else: ?>
									<span style="color:#8899a6;">&mdash;</span>
								<?php endif;
							else: ?>
								<span style="color:#8899a6;">&mdash;</span>
							<?php endif; ?>
						</td>
						<td>
							<?php if ($u['State'] === 'Online'): ?>
								<span class="badge badge-green">Online</span>
							<?php else: ?>
								<span class="badge badge-gray">Offline</span>
							<?php endif; ?>
						</td>
						<td>
							<?php if (canEditUser($u['Privilege'])): ?>
								<a href="index.php?page=admin&amp;uid=<?php echo (int)$u['UId']; ?>" class="btn btn-secondary btn-sm">Manage</a>
								<form method="post" action="index.php?page=admin" style="display:inline;">
									<?php echo csrfField(); ?>
									<input type="hidden" name="target_uid" value="<?php echo (int)$u['UId']; ?>">
									<button type="submit" name="impersonate" class="btn btn-sm" style="background:#7d6608; color:#f9e79f;">View as User</button>
								</form>
							<?php else: ?>
								<span class="btn btn-secondary btn-sm" style="opacity:0.4; cursor:not-allowed;">Manage</span>
							<?php endif; ?>
						</td>
					</tr>
					<?php endforeach; ?>
				</tbody>
			</table>
		<?php endif; ?>
	</div>
	<?php endif; ?>
</div>
<?php
$content = ob_get_clean();

/* end of file */
