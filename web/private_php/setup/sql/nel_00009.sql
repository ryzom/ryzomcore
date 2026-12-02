-- Failed sign ins and registrations, by account and address, so that the login
-- script and the account tool can refuse password guessing however many
-- sessions or connections the guesser uses, and the addresses an account has
-- signed in from (tools/login_throttle.php).
CREATE TABLE IF NOT EXISTS `login_failure` (
  `id` INT UNSIGNED NOT NULL AUTO_INCREMENT,
  `kind` ENUM('login','register','success') CHARACTER SET ascii COLLATE ascii_general_ci NOT NULL DEFAULT 'login',
  `account` VARCHAR(16) CHARACTER SET ascii COLLATE ascii_bin NOT NULL DEFAULT '',
  `address` VARCHAR(48) CHARACTER SET ascii COLLATE ascii_bin NOT NULL DEFAULT '',
  `at` INT UNSIGNED NOT NULL,
  PRIMARY KEY (`id`),
  KEY `kind_account_at` (`kind`, `account`, `at`),
  KEY `kind_address_at` (`kind`, `address`, `at`),
  KEY `at` (`at`)
) ENGINE=InnoDB DEFAULT CHARSET=ascii;
