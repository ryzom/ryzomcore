<?php

	//error_reporting(E_ALL); // extreme debug info ;)
	// PHP's messages name files, queries and the text the services sent back:
	// they go to the error log, never into the page. The command line (the
	// crons, and setup_cli.php, which includes this) keeps showing them.
	if (PHP_SAPI !== 'cli')
	{
		ini_set('display_errors', '0');
		ini_set('log_errors', '1');
	}
	set_time_limit(180); // 3 min time out

	// add the path for the nel class files
	ini_set('include_path',ini_get('include_path') .':./nel/');

	require_once('config.php');

	if (isset($NEL_SETUP_SESSION) && ($NEL_SETUP_SESSION))
		define('NELTOOL_NO_USER_NEEDED', true);

	require_once(NELTOOL_SYSTEMBASE .'functions_common.php');
	require_once(NELTOOL_SYSTEMBASE .'functions_auth.php');

	//assert_options(ASSERT_ACTIVE, 1);
	//assert_options(ASSERT_WARNING, 0);
	//assert_options(ASSERT_QUIET_EVAL, 1);
	//assert_options(ASSERT_CALLBACK, 'nt_common_assert');

	require_once(NELTOOL_SYSTEMBASE .'functions_mysqli.php');
	require_once(NELTOOL_SYSTEMBASE .'smarty/Smarty.class.php');
	require_once(NELTOOL_SYSTEMBASE. 'functions_tool_administration.php');
	require_once(NELTOOL_SYSTEMBASE. 'nel/admin_modules_itf.php');

	// lets set up the database
	$db = new sql_db(NELTOOL_DBHOST, NELTOOL_DBPORT, NELTOOL_DBUSER, NELTOOL_DBPASS, NELTOOL_DBNAME);
	if (!is_object($db)) die("error on db init");

	// lets set up the smarty template engine
	$tpl = new Smarty;
	if (!is_object($tpl)) die("error on smarty init");

	$iPhone = isset($_SERVER['HTTP_USER_AGENT']) && (strstr($_SERVER['HTTP_USER_AGENT'], "iPhone") !== FALSE);
	$tpl->assign('iPhone', $iPhone);

	$tpl->template_dir	= NELTOOL_SYSTEMBASE .'/templates/default/';
	$tpl->compile_dir	= NELTOOL_SYSTEMBASE .'/templates/default_c/';
	$tpl->config_dir	= NELTOOL_SYSTEMBASE .'/templates/config/';
	$tpl->cache_dir		= NELTOOL_SYSTEMBASE .'/templates/cache/';

	$tpl->caching = false;
	$tpl->clear_all_cache();
	if (NELTOOL_DEBUG) $tpl->debugging = false;

	// Escape every {$var} the templates print. None of them escaped anything
	// themselves, so character names, guild names, service names and the text
	// the shard sends back all landed in these pages as markup -- and these
	// are the pages that restart services and move characters. The handful of
	// values that are markup on purpose ask out with |smarty:nodefaults.
	$tpl->default_modifiers = array('escape:"html"');
	// A compiled template is only rebuilt when its source is newer than the
	// compiled copy, and the setting above is not part of that comparison.
	// Naming the compiled files after it gets everything rebuilt once.
	$tpl->compile_id = 'esc';

	if (defined('NELTOOL_NO_USER_NEEDED'))
	{
		// this is used for cron jobs that don't need authentifications when running
	}
	else
	{
		nt_auth_start_session();

		$NELTOOL = array(
						'POST_VARS'		=> &$_POST,
						'GET_VARS'		=> &$_GET,
						'COOKIE_VARS'	=> &$_COOKIE,
						'SESSION_VARS'	=> &$_SESSION,
						'SERVER_VARS'	=> &$_SERVER,
						);

		$nel_user = null;
		$nel_debug = array();

		nt_common_add_debug(date("Y-m-d H:i:s",time()));
		nt_common_add_debug('-- Basic init complete, time to get some work done.');


		// login and session process
		$nt_login_post = false;
		if (isset($NELTOOL['GET_VARS']['mode']) && ($NELTOOL['GET_VARS']['mode'] == 'logout'))
		{
			$nel_user = null;
			nt_auth_stop_session();
			nt_common_redirect('');
			exit();
		}
		elseif (isset($NELTOOL['SESSION_VARS']['nelid']) && !empty($NELTOOL['SESSION_VARS']['nelid']))
		{
			$nel_user = nt_auth_load_user($NELTOOL['SESSION_VARS']['nelid']);
			// a deactivated or deleted account: forget it, or the login
			// form shown below could never be used from this session
			if (!$nel_user) nt_auth_unset_session_var('nelid');
			// the login form sent from another tab of a session that is
			// signed in already: the session stands, and the post is dropped
			// as after a login rather than refused for lacking the token
			elseif (isset($NELTOOL['POST_VARS']['action']) && ($NELTOOL['POST_VARS']['action'] === 'login'))
				$nt_login_post = true;
		}
		// name[]=x would reach trim() as an array, a TypeError on php 8;
		// anything but two strings is shown the login form again
		elseif (isset($NELTOOL['POST_VARS']['nel_login']) && isset($NELTOOL['POST_VARS']['nel_passwd'])
			&& is_string($NELTOOL['POST_VARS']['nel_login']) && is_string($NELTOOL['POST_VARS']['nel_passwd'])
			&& ($NELTOOL['POST_VARS']['action'] == 'login'))
		{
			$nt_login_post = true;
			$nel_user = nt_auth_check_login($NELTOOL['POST_VARS']['nel_login'], $NELTOOL['POST_VARS']['nel_passwd']);
			if ($nel_user)
			{
				// drop any session id the caller may have planted before auth
				session_regenerate_id(true);
				// and the form token of that session: a page that saw it before
				// the sign in must not be able to post as the user afterwards
				nt_auth_unset_session_var('nel_csrf');
				nt_auth_set_session_var('nelid',$nel_user['user_id']);
				nt_auth_set_logging_count($nel_user['user_id']);
				$nel_user['new_login'] = true;
			}
		}

		if (!$nel_user)
		{
			nt_auth_load_login();
			exit();
		}

		nt_common_add_debug('-- User authentification complete.');

		// Every post but the login carries the session token: /admin shares
		// its origin with pages players use, and SameSite=Lax does not stop
		// those from posting here. The login post has no session to hold a
		// token yet, so it takes nothing else along with it. The guild and
		// entity actions check the same token again on their own.
		$tpl->assign('nel_csrf', nt_csrf_token());
		if ($nt_login_post)
		{
			$NELTOOL['POST_VARS'] = array();
		}
		elseif (isset($NELTOOL['SERVER_VARS']['REQUEST_METHOD']) && ($NELTOOL['SERVER_VARS']['REQUEST_METHOD'] === 'POST')
			&& !nt_csrf_check(isset($NELTOOL['POST_VARS']['csrf']) ? $NELTOOL['POST_VARS']['csrf'] : ''))
		{
			header('HTTP/1.1 403 Forbidden');
			$tpl->assign('tool_login_title', 'Refused');
			$tpl->display('index_refused.tpl');
			exit();
		}

		// some site settings

		if (NELTOOL_DEBUG && ($nel_user['group_level'] == 10)) // need to use the array instead of the value being hardcoded
		{
			$tpl->assign('NELTOOL_DEBUG', true); //$nel_debug);
		}

		$tpl->assign('nel_script',			$NELTOOL['SERVER_VARS']['SCRIPT_NAME']);
		$tpl->assign('nel_request_uri', 	basename($NELTOOL['SERVER_VARS']['REQUEST_URI']));
		$tpl->assign('nel_tool_title',		NELTOOL_SITETITLE);
		$tpl->assign('nel_web_base_uri',	NELTOOL_SITEBASE);

		$tpl->assign('tool_title',			"&lt;unknown&gt;");
		$tpl->assign('user_info',			$nel_user['user_name'] .' ('. $nel_user['group_name'] .')');

		// load user & group applications/domains/shards

		$nel_user['access'] = array(
									'applications'			=> tool_admin_applications_get_list(),
									'user_applications'		=> tool_admin_users_applications_get_list($nel_user['user_id']),
									'user_domains'			=> tool_admin_users_domains_get_list($nel_user['user_id']),
									'user_shards'			=> tool_admin_users_shards_get_list($nel_user['user_id']),
									'group_applications'	=> tool_admin_groups_applications_get_list($nel_user['user_group_id']),
									'group_domains'			=> tool_admin_groups_domains_get_list($nel_user['user_group_id']),
									'group_shards'			=> tool_admin_groups_shards_get_list($nel_user['user_group_id']),
									);

		$nel_user['access']['domains'] = tool_admin_users_groups_domains_merge();
		$nel_user['access']['shards'] = tool_admin_users_groups_shards_merge();
		$nel_user['has_lock'] = false;

		//nt_common_add_debug($nel_user);

		// load the user application menu

		$tool_application_list = tool_admin_applications_build_menu_list($nel_user['access']);
		$tpl->assign('nel_menu',			$tool_application_list);
		$tpl->assign('menu_style',			$nel_user['user_menu_style']);
		$tpl->assign('unknown_menu',		'imgs/icon_unknown.png');

		if (isset($nel_user['new_login']))
		{
			$default_user_application_id	= 0;
			if (isset( $nel_user['user_default_application_id']) &&($nel_user['user_default_application_id'] > 0)) {
                $default_user_application_id	= $nel_user['user_default_application_id'];
			}elseif (isset( $nel_user['group_default_application_id']) &&($nel_user['group_default_application_id'] > 0)) {
                $default_user_application_id	= $nel_user['group_default_application_id'];
            }

			if ($default_user_application_id > 0)
			{
				nt_common_add_debug("default application : user:". $nel_user['user_default_application_id'] ." group:". $nel_user['group_default_application_id']);
				$default_user_application_data	= tool_admin_applications_get_default($tool_application_list, $default_user_application_id);
				nt_common_redirect($default_user_application_data['application_uri']);
				exit();
			}
		}

		$nel_tool_extra_css = '';
		if (BG_IMG !== null)
		{
			$nel_tool_extra_css .= "<style><!--\n";
			$nel_tool_extra_css .= "body { background: url(". BG_IMG ."); }\n";
			$nel_tool_extra_css .= "--></style>\n";
		}
		$tpl->assign('nel_tool_extra_css', $nel_tool_extra_css);
		$tpl->assign('system_time',	time());

		nt_common_add_debug('-- Common init. complete.');
	}

?>
