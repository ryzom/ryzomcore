<?php

// Account Management Tool - Account Settings Page

// run through index.php only: opened directly, a page stops here
if (!defined('NEL_ACCOUNT_TOOL'))
	exit;

$pageTitle = t('page.settings');
$uid = $_SESSION['account_uid'];

if ($_SERVER['REQUEST_METHOD'] === 'POST') {
	if (!csrfValidate()) {
		$error = t('common.csrf');
	} elseif (isImpersonating()) {
		// Viewing as another user is for looking, not for taking the account
		// over: these two forms change the password and the email.
		$error = t('settings.impersonating');
	} else {
	$action = isset($_POST['settings_action']) ? $_POST['settings_action'] : '';

	try {
		$db = getNelDatabase();

		if ($action === 'change_password') {
			$currentPass = isset($_POST['current_password']) ? $_POST['current_password'] : '';
			$newPass = isset($_POST['new_password']) ? $_POST['new_password'] : '';
			$confirmPass = isset($_POST['confirm_password']) ? $_POST['confirm_password'] : '';

			if (accountActionThrottled('password')) {
				$error = t('settings.password_throttled');
			} elseif ($currentPass === '' || $newPass === '' || $confirmPass === '') {
				$error = t('settings.all_password_fields');
			} elseif (!accountPasswordAcceptable($newPass)) {
				$error = t('settings.new_password_length', array('min' => accountPasswordMinLength(), 'max' => accountPasswordMaxLength()));
			} elseif ($newPass !== $confirmPass) {
				$error = t('settings.new_password_mismatch');
			} else {
				// Verify current password
				$stmt = $db->prepare('SELECT Password FROM user WHERE UId = :uid');
				$stmt->execute(array(':uid' => $uid));
				$user = $stmt->fetch();

				if ($user && verifyPassword($currentPass, $user['Password'])) {
					$hashedPassword = hashPassword($newPass);
					$stmt = $db->prepare('UPDATE user SET Password = :pass WHERE UId = :uid');
					$stmt->execute(array(':pass' => $hashedPassword, ':uid' => $uid));
					accountActionClearFailures('password');
					// Password change invalidates the prior session id so a
					// stolen cookie cannot keep using the account after the
					// owner rotates credentials; the other sessions of the
					// account end at their next request (refreshAccountSession)
					accountRegenerateSession();
					$_SESSION['account_password_tag'] = accountPasswordTag($hashedPassword);
					$success = t('settings.password_updated');
				} else {
					accountActionRecordFailure('password');
					$error = t('settings.current_incorrect');
				}
			}
		} elseif ($action === 'change_email') {
			$newEmail = isset($_POST['new_email']) ? trim($_POST['new_email']) : '';
			$password = isset($_POST['email_password']) ? $_POST['email_password'] : '';

			if (accountActionThrottled('password')) {
				$error = t('settings.password_throttled');
			} elseif ($newEmail === '' || $password === '') {
				$error = t('settings.email_password_required');
			} elseif (accountEmailError($newEmail) !== '') {
				// not a valid address, or one in the placeholder domain
				$error = accountMessage(accountEmailError($newEmail));
			} else {
				// Verify password
				$stmt = $db->prepare('SELECT Password FROM user WHERE UId = :uid');
				$stmt->execute(array(':uid' => $uid));
				$user = $stmt->fetch();

				if ($user && verifyPassword($password, $user['Password'])) {
					// Check if email is already in use
					$stmt = $db->prepare('SELECT UId FROM user WHERE Email = :email AND UId != :uid');
					$stmt->execute(array(':email' => $newEmail, ':uid' => $uid));
					if ($stmt->fetch()) {
						$error = t('settings.email_in_use');
					} else {
						$stmt = $db->prepare('UPDATE user SET Email = :email WHERE UId = :uid');
						$stmt->execute(array(':email' => $newEmail, ':uid' => $uid));
						$_SESSION['account_email'] = $newEmail;
						accountActionClearFailures('password');
						$success = t('settings.email_updated');
					}
				} else {
					accountActionRecordFailure('password');
					$error = t('settings.password_incorrect');
				}
			}
		}
	} catch (PDOException $e) {
		$error = t('settings.update_failed');
	}
	}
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

	<div class="grid grid-2">
		<div class="card">
			<h2><?php echo th('settings.change_password'); ?></h2>
			<form method="post" action="index.php?page=settings">
				<?php echo csrfField(); ?>
				<input type="hidden" name="settings_action" value="change_password">
				<div class="form-group">
					<label for="current_password"><?php echo th('settings.current_password'); ?></label>
					<input type="password" id="current_password" name="current_password" required>
				</div>
				<div class="form-group">
					<label for="new_password"><?php echo th('settings.new_password'); ?></label>
					<input type="password" id="new_password" name="new_password" required>
				</div>
				<div class="form-group">
					<label for="confirm_password"><?php echo th('settings.confirm_new_password'); ?></label>
					<input type="password" id="confirm_password" name="confirm_password" required>
				</div>
				<div class="form-group">
					<button type="submit" class="btn btn-primary"><?php echo th('settings.update_password'); ?></button>
				</div>
			</form>
		</div>

		<div class="card">
			<h2><?php echo th('settings.change_email'); ?></h2>
			<p style="color:#8899a6; font-size:0.85rem; margin-bottom:1rem;"><?php echo th('settings.current_email', array('email' => $_SESSION['account_email'])); ?></p>
			<form method="post" action="index.php?page=settings">
				<?php echo csrfField(); ?>
				<input type="hidden" name="settings_action" value="change_email">
				<div class="form-group">
					<label for="new_email"><?php echo th('settings.new_email'); ?></label>
					<input type="email" id="new_email" name="new_email" required>
				</div>
				<div class="form-group">
					<label for="email_password"><?php echo th('settings.confirm_password'); ?></label>
					<input type="password" id="email_password" name="email_password" required>
				</div>
				<div class="form-group">
					<button type="submit" class="btn btn-primary"><?php echo th('settings.update_email'); ?></button>
				</div>
			</form>
		</div>
	</div>

	<div class="card settings-language">
		<h2><?php echo th('settings.language'); ?></h2>
		<p style="color:#8899a6; font-size:0.85rem; margin-bottom:1rem;"><?php echo th('settings.language_help'); ?></p>
		<?php echo accountLanguageSwitcher('settings'); ?>
	</div>
</div>
<?php
$content = ob_get_clean();

/* end of file */
