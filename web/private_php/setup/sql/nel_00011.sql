-- The links with which an account invites somebody to make an account (account
-- tool: home.php, register.php, admin.php). Only the sha256 of the code in the
-- link is stored: the link is shown once, when it is made. used_by_uid is 0
-- while the account of the link is being made, then that account.
CREATE TABLE IF NOT EXISTS `invite` (
  `id` INT UNSIGNED NOT NULL AUTO_INCREMENT,
  `token_hash` CHAR(64) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  `inviter_uid` INT NOT NULL,
  `created_at` INT UNSIGNED NOT NULL,
  `expires_at` INT UNSIGNED NOT NULL,
  `used_by_uid` INT NULL DEFAULT NULL,
  `used_at` INT UNSIGNED NULL DEFAULT NULL,
  `withdrawn_at` INT UNSIGNED NULL DEFAULT NULL,
  PRIMARY KEY (`id`),
  UNIQUE KEY `token_hash` (`token_hash`),
  KEY `inviter_uid` (`inviter_uid`)
) ENGINE=InnoDB DEFAULT CHARSET=ascii;

-- Invites that the staff gave an account on top of the setting invite_limit
CREATE TABLE IF NOT EXISTS `invite_extra` (
  `uid` INT NOT NULL,
  `extra` INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`uid`)
) ENGINE=InnoDB DEFAULT CHARSET=ascii;
