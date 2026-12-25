<?php

// Account Management Tool - Registration Page

// run through index.php only: opened directly, a page stops here
if (!defined('NEL_ACCOUNT_TOOL'))
	exit;

$pageTitle = t('page.register');

// Sites that hand out accounts by other means can close this page from the
// dev settings; the login service has the same idea in $ALLOW_UNKNOWN.
// Default closed: an open public registration form on a freshly installed
// shard is rarely what operators want.
$registrationOpen = getSetting('registration_open', '0') !== '0';

// The link of an invite (page=register&invite=..., which the form carries on)
// opens this page while the registration is closed too. The account it makes is
// like that of any other registration. The page does not say whose invite it
// is: the name of an account is half of what signs it in.
$invite = null;
$inviteToken = isset($_POST['invite']) ? $_POST['invite'] : (isset($_GET['invite']) ? $_GET['invite'] : '');
if ($inviteToken !== '') {
	try {
		$invite = inviteFind(getNelDatabase(), $inviteToken);
	} catch (PDOException $e) {
		// as if there was no invite
	}
	if (!$invite) {
		$inviteToken = '';
		$error = t('register.invite_invalid');
	}
}
$inviteTaken = false;

if (!$registrationOpen && !$invite) {
	if ($error === '') {
		$error = t('register.closed');
	}
} elseif ($_SERVER['REQUEST_METHOD'] === 'POST' && isset($_POST['register_submit'])) {
	if (!csrfValidate()) {
		$error = t('common.csrf');
	} elseif (accountActionThrottled('register')) {
		$error = t('register.throttled');
	} else {
		$login = isset($_POST['login']) ? trim($_POST['login']) : '';
		$email = isset($_POST['email']) ? trim($_POST['email']) : '';
		$password = isset($_POST['password']) ? $_POST['password'] : '';
		$confirm = isset($_POST['confirm']) ? $_POST['confirm'] : '';

	// Validate inputs
	$error = accountMessage(accountNewFieldsError($login, $email, $password, $confirm));
	if ($error === '') {
		// Count this attempt before the uniqueness probes so enumeration
		// still burns the rate limit.
		accountActionRecordFailure('register');
		try {
			$db = getNelDatabase();

			// Default privileges for self-registration: known codes
			// only, and never staff ranks (those come from admin).
			$lowRisk = array_values(array_diff(knownPrivilegeCodes(), highRiskPrivilegeCodes()));
			$defaultPriv = sanitizePrivilegeString(
				getSetting('default_privileges', ''),
				$lowRisk
			);

			// Default permissions based on domain access setting
			$accessSetting = getSetting('default_access_domains', 'ds_open');

			// Registrations from one address are also limited in the
			// database, which a new session does not reset
			// (tools/login_throttle.php); every attempt counts.
			list($throttleId, $throttled) = registerThrottleBegin($db);
			if ($throttled) {
				loginThrottleForget($db, $throttleId);
				$created = array('error' => t('register.throttled'), 'uid' => 0);
			} elseif ($invite && !($inviteTaken = inviteClaim($db, $invite['id']))) {
				// somebody else used the link since it was looked up
				$created = array('error' => t('register.invite_invalid'), 'uid' => 0);
				$invite = null;
				$inviteToken = '';
			} else {
				// Refuses a taken username or email, else creates the user in
				// the nel user table with its permissions
				$created = accountCreate($db, $login, $email, $password, $confirm,
					$defaultPriv, explode(',', $accessSetting));
				if ($inviteTaken) {
					if ($created['error'] !== '') {
						inviteRelease($db, $invite['id']);
					} else {
						inviteFinish($db, $invite['id'], $created['uid']);
					}
				}
			}
			if ($created['error'] !== '') {
				$error = accountMessage($created['error']);
			} else {
				$uid = $created['uid'];

				// Log the user in immediately, from the row as it was stored,
				// like any other sign in
				accountActionClearFailures('register');
				$stmt = $db->prepare('SELECT UId, Login, Email, Privilege, Password FROM user WHERE UId = :uid');
				$stmt->execute(array(':uid' => (int)$uid));
				$user = $stmt->fetch();
				if (!$user) {
					redirect('login');
				}
				accountSignIn($user);
				redirect('home');
			}
		} catch (PDOException $e) {
			if ($inviteTaken) {
				// the link stays used if the account exists all the same
				try {
					$db = getNelDatabase();
					$stmt = $db->prepare('SELECT UId FROM user WHERE Login = :login');
					$stmt->execute(array(':login' => $login));
					if (!$stmt->fetch()) {
						inviteRelease($db, $invite['id']);
					}
				} catch (PDOException $e2) {
					// it stays used
				}
			}
			$error = t('register.failed');
		}
	}
	}
}

ob_start();
?>
<div class="auth-container">
	<div class="auth-card">
		<h1><?php echo th('page.register'); ?></h1>
		<p class="subtitle"><?php echo th('login.subtitle', array('site' => accountSiteName())); ?></p>
		<?php if ($error): ?>
			<div class="alert alert-error"><?php echo h($error); ?></div>
		<?php endif; ?>
		<?php if ($registrationOpen || $invite): ?>
		<?php if ($invite): ?>
			<p class="subtitle"><?php echo th('register.invited'); ?></p>
		<?php endif; ?>
		<form method="post" action="index.php?page=register">
			<?php echo csrfField(); ?>
			<?php if ($invite): ?>
			<input type="hidden" name="invite" value="<?php echo h($inviteToken); ?>">
			<?php endif; ?>
			<div class="form-group">
				<label for="login"><?php echo th('common.username'); ?></label>
				<input type="text" id="login" name="login" required autofocus
					value="<?php echo isset($_POST['login']) ? h($_POST['login']) : ''; ?>">
			</div>
			<div class="form-group">
				<label for="email"><?php echo th('common.email'); ?></label>
				<input type="email" id="email" name="email" required
					value="<?php echo isset($_POST['email']) ? h($_POST['email']) : ''; ?>">
			</div>
			<div class="form-group">
				<label for="password"><?php echo th('common.password'); ?></label>
				<input type="password" id="password" name="password" required>
			</div>
			<div class="form-group">
				<label for="confirm"><?php echo th('register.confirm'); ?></label>
				<input type="password" id="confirm" name="confirm" required>
			</div>
			<div class="form-group">
				<button type="submit" name="register_submit" class="btn btn-primary"><?php echo th('register.submit'); ?></button>
			</div>
		</form>
		<?php endif; ?>
		<div class="auth-links">
			<?php echo th('register.have_account'); ?> <a href="index.php?page=login"><?php echo th('register.sign_in'); ?></a>
		</div>
	</div>
</div>
<?php
$content = ob_get_clean();

/* end of file */
