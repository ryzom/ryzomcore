-- The tickets that players write in the Customer Support window of the game, and
-- the answers of the staff (tools/support_ticket.php). uid is the account of the
-- writer, checked against the login of the game; details holds what the client
-- says about itself and is not checked.
CREATE TABLE IF NOT EXISTS `support_ticket` (
  `id` INT UNSIGNED NOT NULL AUTO_INCREMENT,
  `uid` INT UNSIGNED NOT NULL,
  `char_name` VARCHAR(64) NOT NULL DEFAULT '',
  `shard_id` INT NOT NULL DEFAULT '0',
  `category` VARCHAR(16) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  `state` ENUM('open','closed') NOT NULL DEFAULT 'open',
  `at` INT UNSIGNED NOT NULL,
  `text` TEXT NOT NULL,
  `details` TEXT NOT NULL,
  `answer` TEXT NOT NULL,
  `answered_by` INT UNSIGNED NOT NULL DEFAULT '0',
  `answered_at` INT UNSIGNED NOT NULL DEFAULT '0',
  PRIMARY KEY (`id`),
  KEY `uid_at` (`uid`, `at`),
  KEY `state_id` (`state`, `id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
