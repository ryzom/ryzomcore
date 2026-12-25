<?php

// Account Management Tool - Login Page

// run through index.php only: opened directly, a page stops here
if (!defined('NEL_ACCOUNT_TOOL'))
	exit;

$pageTitle = t('page.login');

if ($_SERVER['REQUEST_METHOD'] === 'POST' && isset($_POST['login_submit'])) {
	if (!csrfValidate()) {
		$error = t('common.csrf');
	} else {
		$login = isset($_POST['login']) ? trim($_POST['login']) : '';
		$password = isset($_POST['password']) ? $_POST['password'] : '';

		if ($login === '' || $password === '') {
			$error = t('login.need_both');
		} else {
			try {
				$db = getNelDatabase();
				// the attempts are counted in the database, by account and by
				// address, as for the login of the game (tools/login_throttle.php):
				// a new session gives a guesser nothing
				$throttleAccount = loginThrottleAccount($db, $login);
				list($throttleId, $throttled) = loginThrottleBegin($db, $throttleAccount);
				if ($throttled) {
					loginThrottleForget($db, $throttleId);
					$error = t('login.throttled');
				} else {
					$stmt = $db->prepare('SELECT UId, Login, Password, Email, Privilege FROM user WHERE Login = :login');
					$stmt->execute(array(':login' => $login));
					$user = $stmt->fetch();

					if ($user && verifyPassword($password, $user['Password'])) {
						// a failed clean up of the count must not refuse a right password
						try {
							loginThrottleClear($db, $throttleAccount);
						} catch (PDOException $e) {
							error_log('account tool: login throttle clear failed: ' . $e->getMessage());
						}
						accountSignIn($user);
						redirect('home');
					} else {
						// the attempt stays and counts
						$error = t('login.invalid');
					}
				}
			} catch (PDOException $e) {
				$error = t('common.db_failed');
			}
		}
	}
}

ob_start();
?>
<div class="auth-container">
	<div class="auth-card">
		<h1><?php echo th('page.login'); ?></h1>
		<p class="subtitle"><?php echo th('login.subtitle', array('site' => accountSiteName())); ?></p>
		<?php if ($error): ?>
			<div class="alert alert-error"><?php echo h($error); ?></div>
		<?php endif; ?>
		<form method="post" action="index.php?page=login">
			<?php echo csrfField(); ?>
			<div class="form-group">
				<label for="login"><?php echo th('common.username'); ?></label>
				<input type="text" id="login" name="login" required autofocus
					value="<?php echo isset($_POST['login']) ? h($_POST['login']) : ''; ?>">
			</div>
			<div class="form-group">
				<label for="password"><?php echo th('common.password'); ?></label>
				<input type="password" id="password" name="password" required>
			</div>
			<div class="form-group">
				<button type="submit" name="login_submit" class="btn btn-primary"><?php echo th('login.submit'); ?></button>
			</div>
		</form>
		<?php if (getSetting('registration_open', '0') !== '0'): ?>
		<div class="auth-links">
			<?php echo th('login.no_account'); ?> <a href="index.php?page=register"><?php echo th('login.create_one'); ?></a>
		</div>
		<?php endif; ?>
	</div>
</div>
<?php
$content = ob_get_clean();

/* end of file */
