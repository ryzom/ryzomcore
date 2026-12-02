<?php

	require_once('../config.php');

	define('NELTOOL_LOADED', true);

	// database information for nel tool
	define('NELTOOL_DBHOST', $cfg['db']['tool']['host']);
	define('NELTOOL_DBPORT', $cfg['db']['tool']['port']);
	define('NELTOOL_DBUSER', $cfg['db']['tool']['user']);
	define('NELTOOL_DBPASS', $cfg['db']['tool']['pass']);
	define('NELTOOL_DBNAME', $cfg['db']['tool']['name']);

	// site paths definitions: the script's own path, as PHP_SELF also holds
	// whatever the request put after it (index.php/anything)
	define('NELTOOL_SITEBASE',  dirname($_SERVER['SCRIPT_NAME']) .'/');
	define('NELTOOL_SYSTEMBASE', dirname(__FILE__) .'/');
	define('NELTOOL_LOGBASE', NELTOOL_SYSTEMBASE .'/logs/');
	define('NELTOOL_IMGBASE', NELTOOL_SYSTEMBASE .'/imgs/');

	if ((strtoupper(substr(PHP_OS, 0, 3)) === 'WIN'))
	{
		// the quick start passes the rrdtool of the externals package (RC_RRDTOOL_DIR), otherwise it comes from the PATH
		$rrdToolDir = getenv('RC_RRDTOOL_DIR');
		define('NELTOOL_RRDTOOL', $rrdToolDir ? escapeshellarg($rrdToolDir . '/bin/rrdtool.exe') : 'rrdtool.exe');
	}
	else
	{
		define('NELTOOL_RRDTOOL', '/usr/bin/rrdtool');
	}
    define('NELTOOL_RRDSYSBASE', NELTOOL_SYSTEMBASE . 'graphs_output/');
    define('NELTOOL_RRDWEBBASE', NELTOOL_SITEBASE . 'graphs_output/');

	define('NELTOOL_SITETITLE', 'Ryzom Core Admin');
	define('NELTOOL_SESSIONID', 'sid');

	// When true, group_level 10 users see the service/SQL debug dump in the
	// page footer. Off by default so a production install does not ship that
	// surface open; turn it on in a local config when you need it.
	define('NELTOOL_DEBUG', false);

	// SQL table names
	define('NELDB_PREFIX', 'neltool_');

	// for later use
	// the config table will gather some of the settings
	// that are currently written in this config.php file
	//define('NELDB_CONFIG_TABLE', 				NELDB_PREFIX .'config');

	define('NELDB_USER_TABLE', 					NELDB_PREFIX .'users');
	define('NELDB_GROUP_TABLE', 				NELDB_PREFIX .'groups');

	define('NELDB_LOG_TABLE',					NELDB_PREFIX .'logs');
	define('NELDB_NOTE_TABLE',					NELDB_PREFIX .'notes');

	define('NELDB_STAT_HD_TIME_TABLE',			NELDB_PREFIX .'stats_hd_times');
	define('NELDB_STAT_HD_TABLE',				NELDB_PREFIX .'stats_hd_datas');

	define('NELDB_ANNOTATION_TABLE',			NELDB_PREFIX .'annotations');
	define('NELDB_LOCK_TABLE',					NELDB_PREFIX .'locks');

	define('NELDB_APPLICATION_TABLE',			NELDB_PREFIX .'applications');
	define('NELDB_GROUP_APPLICATION_TABLE',		NELDB_PREFIX .'group_applications');
	define('NELDB_USER_APPLICATION_TABLE',		NELDB_PREFIX .'user_applications');

	define('NELDB_DOMAIN_TABLE',				NELDB_PREFIX .'domains');
	define('NELDB_USER_DOMAIN_TABLE',			NELDB_PREFIX .'user_domains');
	define('NELDB_GROUP_DOMAIN_TABLE',			NELDB_PREFIX .'group_domains');

	define('NELDB_SHARD_TABLE',					NELDB_PREFIX .'shards');
	define('NELDB_USER_SHARD_TABLE',			NELDB_PREFIX .'user_shards');
	define('NELDB_GROUP_SHARD_TABLE',			NELDB_PREFIX .'group_shards');

	define('NELDB_RESTART_GROUP_TABLE',			NELDB_PREFIX .'restart_groups');
	define('NELDB_RESTART_MESSAGE_TABLE',		NELDB_PREFIX .'restart_messages');
	define('NELDB_RESTART_SEQUENCE_TABLE',		NELDB_PREFIX .'restart_sequences');

	define('VIEW_DELAY', 0);
	define('HARDWARE_REFRESH', 600);
    define('LOCK_TIMEOUT', 1800);
    define('BG_IMG', 'imgs/bg_live.png');

	// Optional MFS forum proxy identity used by the guild locator. Leave the
	// token empty to keep the legacy user_login=support path (host still
	// comes from domain_mfs_web and must pass the hostname allowlist).
	if (!defined('NELTOOL_MFS_USER_LOGIN'))
		define('NELTOOL_MFS_USER_LOGIN', 'support');
	if (!defined('NELTOOL_MFS_SERVICE_TOKEN'))
		define('NELTOOL_MFS_SERVICE_TOKEN', '');

	// The log analyser lists, shows and hands out every file of a domain's
	// LAS Admin Path (set under Admin, Domains). That path has to lie inside
	// this directory of the web server, a dedicated folder for the log
	// analyser files (never the root of a file system), and never inside
	// the web tree. Empty turns the log analyser's file list and viewer off.
	if (!defined('NELTOOL_LAS_ROOT'))
		define('NELTOOL_LAS_ROOT', '');

	$nel_user_group_levels	= array(array(	'level_id'		=>	0,
											'level_name'	=>	'Normal'),
									array(	'level_id'		=>	10,
											'level_name'	=>	'Administrator'),
									);

	// Restart sequence notifications: who gets them, and the From address
	// they go out with. No recipient, or an empty From, sends no mail. Both
	// may be set in the web configuration loaded above, which is kept.
	if (!isset($restart_notification_emails))
		$restart_notification_emails = array();
	if (!defined('NELTOOL_EMAIL_FROM'))
		define('NELTOOL_EMAIL_FROM', '');

?>
