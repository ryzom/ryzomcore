<?php

	require_once('common.php');
	require_once('functions_tool_main.php');
	require_once('functions_tool_guild_locator.php');

	if (!tool_admin_applications_check('tool_guild_locator'))	nt_common_redirect('index.php');

	nt_common_add_debug('-- Starting on \'tool_guild_locator.php\'');

	$tpl->assign('tool_title', "Guild Locator");

	$view_domain_id = nt_auth_get_session_var('view_domain_id');
	$view_shard_id 	= nt_auth_get_session_var('view_shard_id');

	if (!$view_domain_id)
	{
		$view_domain_id	= $nel_user['group_default_domain_id'];
		$view_shard_id	= $nel_user['group_default_shard_id'];
		nt_auth_set_session_var('view_domain_id', $view_domain_id);
		nt_auth_set_session_var('view_shard_id', $view_shard_id);
	}

	// The grade changes and the recovery of a forum thread are links that
	// carry the session token. Each one runs once and ends in a redirect to
	// the guild's page, whatever happened, with what happened kept for that
	// page (tool_gl_link_action_done): a page at the link's address would hand
	// the token on in the Referer of its images and scripts, and its refresh
	// would run the action again.
	$tool_gl_link_action = null;
	if (!isset($NELTOOL['POST_VARS']['services_gl']) && isset($NELTOOL['GET_VARS']['services_gl']))
	{
		if (in_array($NELTOOL['GET_VARS']['services_gl'], array('setleader', 'promote', 'demote'), true))
			$tool_gl_link_action = $NELTOOL['GET_VARS']['services_gl'];
		elseif (($NELTOOL['GET_VARS']['services_gl'] === 'dumpguild')
			&& isset($NELTOOL['GET_VARS']['subservices_gl']) && ($NELTOOL['GET_VARS']['subservices_gl'] === 'recoverthread'))
			$tool_gl_link_action = 'recoverthread';
	}
	$tool_gl_result	= null;		// the lines kept for the guild's page
	$tool_gl_sent	= false;	// whether the action went out to a service
	if ($tool_gl_link_action !== null)
	{
		$tool_gl_service		= (isset($NELTOOL['GET_VARS']['servicealias']) && is_string($NELTOOL['GET_VARS']['servicealias'])) ? $NELTOOL['GET_VARS']['servicealias'] : '';
		$tool_gl_shard_id		= isset($NELTOOL['GET_VARS']['guildshardid']) ? (int)$NELTOOL['GET_VARS']['guildshardid'] : 0;
		$tool_gl_guild_id		= isset($NELTOOL['GET_VARS']['guildid']) ? (int)$NELTOOL['GET_VARS']['guildid'] : 0;

		// The link names the domain of the page it was on. The domain links
		// below move the session to the domain they name, so a link from a
		// page of another tab would run its action on the domain this session
		// shows now, or move the session there: neither, it is refused.
		if (!isset($NELTOOL['GET_VARS']['domain']) || !is_string($NELTOOL['GET_VARS']['domain'])
			|| ($NELTOOL['GET_VARS']['domain'] !== (string)$view_domain_id))
		{
			// to the page without a guild: a guild of these ids in the domain
			// shown now is another guild
			tool_gl_link_action_done('', 0, 0,
				array('Refused: the link is from a page of another domain than the one selected now.'));
		}
	}
	// what a link action did, on the page of its guild that it redirected to,
	// or on the page without a guild for a link that names none or was refused
	$tool_gl_kept = null;
	if (($tool_gl_link_action === null) && !isset($NELTOOL['GET_VARS']['services_gl']) && !isset($NELTOOL['POST_VARS']['services_gl']))
	{
		$tool_gl_kept = tool_gl_take_result('', 0, 0);
	}
	elseif (($tool_gl_link_action === null) && isset($NELTOOL['GET_VARS']['services_gl']) && ($NELTOOL['GET_VARS']['services_gl'] === 'dumpguild'))
	{
		$tool_gl_kept = tool_gl_take_result(
			(isset($NELTOOL['GET_VARS']['servicealias']) && is_string($NELTOOL['GET_VARS']['servicealias'])) ? $NELTOOL['GET_VARS']['servicealias'] : '',
			isset($NELTOOL['GET_VARS']['guildshardid']) ? (int)$NELTOOL['GET_VARS']['guildshardid'] : 0,
			isset($NELTOOL['GET_VARS']['guildid']) ? (int)$NELTOOL['GET_VARS']['guildid'] : 0);
	}

	if (isset($NELTOOL['GET_VARS']['domain']))
	{
		if ($view_domain_id != $NELTOOL['GET_VARS']['domain'])
		{
			$view_domain_id = $NELTOOL['GET_VARS']['domain'];
			nt_auth_set_session_var('view_domain_id', $view_domain_id);

			$view_shard_id = null;
			nt_auth_unset_session_var('view_shard_id');
		}
	}

	if (isset($NELTOOL['GET_VARS']['shard']))
	{
		$view_shard_id = $NELTOOL['GET_VARS']['shard'];
		nt_auth_set_session_var('view_shard_id', $view_shard_id);
	}

	if (!tool_main_check_user_domain($view_domain_id))	$view_domain_id = null;
	if (!tool_main_check_user_shard($view_shard_id, $view_domain_id))	$view_shard_id	= null;

	if (isset($NELTOOL['GET_VARS']['refdata']))
	{
		tool_main_apply_refdata_from_get($NELTOOL['GET_VARS']['refdata']);
	}

	$current_refresh_rate = nt_auth_get_session_var('current_refresh_rate');

	if (isset($_POST['services_refresh']))
	{
		$new_refresh = tool_main_refresh_rate_validate($_POST['services_refresh']);
		if ($current_refresh_rate != $new_refresh)
		{
			$current_refresh_rate = $new_refresh;
			nt_auth_set_session_var('current_refresh_rate',$current_refresh_rate);
		}
	}

	$current_refresh_rate = tool_main_refresh_rate_validate($current_refresh_rate);
	if ($current_refresh_rate > 0)
	{
		$tpl->assign('nel_tool_refresh',	'<meta http-equiv=refresh content="'. (int)$current_refresh_rate .'">');
	}

	$tpl->assign('tool_refresh_list',		$refresh_rates);
	$tpl->assign('tool_refresh_rate',		$current_refresh_rate);

	$tpl->assign('tool_domain_list',		$nel_user['access']['domains']);
	$tpl->assign('tool_domain_selected',	$view_domain_id);

	$tpl->assign('tool_shard_list',			$nel_user['access']['shards']);
	$tpl->assign('tool_shard_selected',		$view_shard_id);

	$tool_shard_filters	= tool_main_get_shard_ids($view_shard_id, $view_domain_id);
	$tpl->assign('tool_shard_filters',		$tool_shard_filters);

	if (tool_admin_applications_check('tool_guild_locator_manage_guild'))	$tpl->assign('restriction_tool_guild_locator_manage_guild',true);
	if (tool_admin_applications_check('tool_guild_locator_manage_members'))	$tpl->assign('restriction_tool_guild_locator_manage_members',true);
	if (tool_admin_applications_check('tool_guild_locator_manage_forums'))	$tpl->assign('restriction_tool_guild_locator_manage_forums',true);

	$tpl->assign('nel_csrf', nt_csrf_token());

	if ($view_domain_id)
	{
		$tool_as_error = null;

		$AS_Name = tool_main_get_domain_name($view_domain_id);
		$AS_Host = tool_main_get_domain_host($view_domain_id);
		$AS_Port = tool_main_get_domain_port($view_domain_id);
		$AS_ShardName	= tool_main_get_shard_name($view_shard_id);
		$MFS_Web		= tool_main_get_domain_data($view_domain_id, 'domain_mfs_web');

		$tpl->assign('tool_page_title', 'Guild Locator - '. $AS_Name . ($AS_ShardName != '' ? ' / '. $AS_ShardName : ''));

		$tool_as_error = null;

		if ($AS_Host && $AS_Port)
		{
			$adminService = new MyAdminService;
			if (@$adminService->connect($AS_Host, $AS_Port, $res) === false)
			{
				nt_common_add_debug($res);
				$tpl->assign('tool_domain_error', $res );
			}
			else
			{
				$tool_services_gl = null;
				if		(isset($NELTOOL['POST_VARS']['services_gl']))	$tool_services_gl = $NELTOOL['POST_VARS']['services_gl'];
				elseif	(isset($NELTOOL['GET_VARS']['services_gl']))	$tool_services_gl = $NELTOOL['GET_VARS']['services_gl'];

				// A link can name any action, and refdata in it fills the
				// form fields, so the guild name and description are only
				// changed by a posted form that carries the session token.
				$tool_gl_form_posted = (isset($NELTOOL['SERVER_VARS']['REQUEST_METHOD']) && ($NELTOOL['SERVER_VARS']['REQUEST_METHOD'] === 'POST'))
					&& nt_csrf_check(isset($NELTOOL['POST_VARS']['csrf']) ? $NELTOOL['POST_VARS']['csrf'] : '');

				if ($tool_services_gl)
				{
					$tpl->assign('tool_post_data',	nt_pack_request_data($NELTOOL['POST_VARS']));

					switch ($tool_services_gl)
					{
						case 'display guilds':

							$service_list = tool_main_get_checked_services($adminService, $tool_shard_filters);
							if (sizeof($service_list))
							{
								$service_command = 'dumpGuildList local';

								nt_log("Domain '$AS_Name' : '$service_command' on ". implode(', ',array_values($service_list)));

								$tpl->assign('tool_service_select_list', array_combine($service_list, $service_list));
								$tpl->assign('tool_execute_result', '');
								$command_return_data = array();

								reset($service_list);
								foreach($service_list as $service)
								{
									//nt_common_add_debug("about to run 'displayPlayers' on '$service' ...");

									$adminService->serviceCmd($service, $service_command);
									if (!$adminService->waitCallback())
									{
										nt_common_add_debug('Error while waiting for callback on service \''. $service .'\' for command : '. $service_command);
									}
									else
									{
										// the locator displays a nice output, no need for the raw one
										//$tpl->assign('tool_execute_command', 	$service_command);
									}
								}

								if (sizeof($command_return_data))
								{
									$guild_data = tool_gl_parse_dump_guild_list($command_return_data);
									$tpl->assign('tool_guild_data',	$guild_data);
								}
							}

							break;

						case 'update name':

							if (($tool_services_gl == 'update name') && tool_admin_applications_check('tool_guild_locator_manage_guild'))
							{
								$service		= isset($NELTOOL['POST_VARS']['servicealias']) ? $NELTOOL['POST_VARS']['servicealias'] : '';
								$guild_shard_id = isset($NELTOOL['POST_VARS']['guildshardid']) ? (int)$NELTOOL['POST_VARS']['guildshardid'] : 0;
								$guild_id		= isset($NELTOOL['POST_VARS']['guildid']) ? (int)$NELTOOL['POST_VARS']['guildid'] : 0;
								$new_guild_name = isset($NELTOOL['POST_VARS']['new_guild_name']) ? $NELTOOL['POST_VARS']['new_guild_name'] : '';

								$new_guild_name = trim($new_guild_name);
								if (!$tool_gl_form_posted)
								{
									$tpl->assign('tool_guild_errors',	array('Refused: a guild is only renamed from the form on this page.'));
								}
								else if (!tool_main_valid_service_alias($service) || $guild_shard_id <= 0 || $guild_id <= 0)
								{
									$tpl->assign('tool_guild_errors',	array('Invalid service or guild id.'));
								}
								else if (!tool_main_check_services_allowed($adminService, $tool_shard_filters, array($service)))
								{
									nt_common_add_debug('update name refused: service not on a shard of this user');
								}
								else if (preg_match('/^[a-zA-Z0-9 ]+$/D', $new_guild_name))
								{
									// this is a small hack that was done by daniel so i could use the renameGuild command without an EID
									$new_guild_name = tool_main_frame_quoted_arg($new_guild_name, 64);
									$service_command = 'renameGuild admin_tool '. $guild_shard_id .':'. $guild_id .' "'. $new_guild_name .'"';

									nt_log("Domain '$AS_Name' : '$service_command' on ". $service);

									$tpl->assign('tool_execute_result', '');
									$command_return_data = array();

									$adminService->serviceCmd($service, $service_command);
									if (!$adminService->waitCallback())
									{
										nt_common_add_debug('Error while waiting for callback on service \''. $service .'\' for command : '. $service_command);
									}
									else
									{
										// tool_guild_errors
									}
								}
								else
								{
									$tpl->assign('tool_guild_errors',	array('New name contains illegal characters.'));
								}

								$NELTOOL['GET_VARS']['servicealias']	= $service;
								$NELTOOL['GET_VARS']['guildshardid']	= $guild_shard_id;
								$NELTOOL['GET_VARS']['guildid']			= $guild_id;
							}

						case 'update description':

							if (($tool_services_gl == 'update description') && tool_admin_applications_check('tool_guild_locator_manage_guild'))
							{
								$service		= isset($NELTOOL['POST_VARS']['servicealias']) ? $NELTOOL['POST_VARS']['servicealias'] : '';
								$guild_shard_id = isset($NELTOOL['POST_VARS']['guildshardid']) ? (int)$NELTOOL['POST_VARS']['guildshardid'] : 0;
								$guild_id		= isset($NELTOOL['POST_VARS']['guildid']) ? (int)$NELTOOL['POST_VARS']['guildid'] : 0;
								$new_guild_desc	= isset($NELTOOL['POST_VARS']['new_guild_description']) ? $NELTOOL['POST_VARS']['new_guild_description'] : '';

								$new_guild_desc = trim($new_guild_desc);
								if (!$tool_gl_form_posted)
								{
									$tpl->assign('tool_guild_errors',	array('Refused: a guild description is only changed from the form on this page.'));
								}
								else if (!tool_main_valid_service_alias($service) || $guild_shard_id <= 0 || $guild_id <= 0)
								{
									$tpl->assign('tool_guild_errors',	array('Invalid service or guild id.'));
								}
								else if (!tool_main_check_services_allowed($adminService, $tool_shard_filters, array($service)))
								{
									nt_common_add_debug('update description refused: service not on a shard of this user');
								}
								else if (preg_match('/^[a-zA-Z0-9 ]+$/D', $new_guild_desc))
								{
									$new_guild_desc = tool_main_frame_quoted_arg($new_guild_desc, 128);
									$service_command = 'setGuildDescription '. $guild_shard_id .':'. $guild_id .' "'. $new_guild_desc .'"';

									nt_log("Domain '$AS_Name' : '$service_command' on ". $service);

									$tpl->assign('tool_execute_result', '');
									$command_return_data = array();

									$adminService->serviceCmd($service, $service_command);
									if (!$adminService->waitCallback())
									{
										nt_common_add_debug('Error while waiting for callback on service \''. $service .'\' for command : '. $service_command);
									}
									else
									{
										// tool_guild_errors
									}

								}
								else
								{
									$tpl->assign('tool_guild_errors',	array('New description contains illegal characters.'));
								}

								$NELTOOL['GET_VARS']['servicealias']	= $service;
								$NELTOOL['GET_VARS']['guildshardid']	= $guild_shard_id;
								$NELTOOL['GET_VARS']['guildid']			= $guild_id;
							}

						case 'setleader':

							// Grade changes are still GET links (templates build
							// them that way); frame every id before it reaches AES,
							// and require the session CSRF token so a forged link
							// cannot promote someone when the operator is logged in.
							if (($tool_services_gl == 'setleader') && tool_admin_applications_check('tool_guild_locator_manage_members'))
							{
								$service		= isset($NELTOOL['GET_VARS']['servicealias']) ? $NELTOOL['GET_VARS']['servicealias'] : '';
								$guild_shard_id = isset($NELTOOL['GET_VARS']['guildshardid']) ? (int)$NELTOOL['GET_VARS']['guildshardid'] : 0;
								$guild_id		= isset($NELTOOL['GET_VARS']['guildid']) ? (int)$NELTOOL['GET_VARS']['guildid'] : 0;
								$member_eid		= isset($NELTOOL['GET_VARS']['eid']) ? $NELTOOL['GET_VARS']['eid'] : '';
								$csrf			= isset($NELTOOL['GET_VARS']['csrf']) ? $NELTOOL['GET_VARS']['csrf'] : '';

								if (!nt_csrf_check($csrf))
								{
									nt_common_add_debug('setleader refused: bad csrf token');
									$tool_gl_result = array('Refused: the link does not carry the token of this session (a page from before the last sign in?).');
								}
								else if (tool_main_valid_service_alias($service)
									&& $guild_shard_id > 0 && $guild_id > 0
									&& tool_main_valid_entity_id($member_eid)
									&& tool_main_check_services_allowed($adminService, $tool_shard_filters, array($service)))
								{
									// guildSetLeader <guildName|<shardId>:<guildId> <member eid>
									$service_command = 'guildSetLeader '. $guild_shard_id .':'. $guild_id .' '. $member_eid;

									nt_log("Domain '$AS_Name' : '$service_command' on ". $service);

									$tpl->assign('tool_execute_result', '');
									$command_return_data = array();

									$adminService->serviceCmd($service, $service_command);
									$tool_gl_sent = true;
									if (!$adminService->waitCallback())
									{
										nt_common_add_debug('Error while waiting for callback on service \''. $service .'\' for command : '. $service_command);
										$tool_gl_result = array('Sent, but the service gave no answer.');
									}
									else
									{
										$tool_gl_result = tool_gl_parse_grade_change($command_return_data);
									}
								}
								else
								{
									nt_common_add_debug('setleader refused: invalid service, guild or eid');
									$tool_gl_result = array('Refused: invalid service, guild or member, or the service is not on a shard you have access to.');
								}

							}


						case 'promote':

							if (($tool_services_gl == 'promote') && tool_admin_applications_check('tool_guild_locator_manage_members'))
							{
								$service		= isset($NELTOOL['GET_VARS']['servicealias']) ? $NELTOOL['GET_VARS']['servicealias'] : '';
								$guild_shard_id = isset($NELTOOL['GET_VARS']['guildshardid']) ? (int)$NELTOOL['GET_VARS']['guildshardid'] : 0;
								$guild_id		= isset($NELTOOL['GET_VARS']['guildid']) ? (int)$NELTOOL['GET_VARS']['guildid'] : 0;
								$member_eid		= isset($NELTOOL['GET_VARS']['eid']) ? $NELTOOL['GET_VARS']['eid'] : '';
								$member_grade	= isset($NELTOOL['GET_VARS']['grade']) ? $NELTOOL['GET_VARS']['grade'] : '';
								$csrf			= isset($NELTOOL['GET_VARS']['csrf']) ? $NELTOOL['GET_VARS']['csrf'] : '';

								$new_grade		= 'Member';
								if		($member_grade == 'Officer')		$new_grade = 'Officer';
								elseif	($member_grade == 'HighOfficer')	$new_grade = 'HighOfficer';

								if (!nt_csrf_check($csrf))
								{
									nt_common_add_debug('promote refused: bad csrf token');
									$tool_gl_result = array('Refused: the link does not carry the token of this session (a page from before the last sign in?).');
								}
								else if (tool_main_valid_service_alias($service)
									&& $guild_shard_id > 0 && $guild_id > 0
									&& tool_main_valid_entity_id($member_eid)
									&& tool_main_check_services_allowed($adminService, $tool_shard_filters, array($service)))
								{
									// guildSetGrade <guildName|<shardId>:<guildId> <member eid> <grade>
									$service_command = 'guildSetGrade '. $guild_shard_id .':'. $guild_id .' '. $member_eid .' '. $new_grade;

									nt_log("Domain '$AS_Name' : '$service_command' on ". $service);

									$tpl->assign('tool_execute_result', '');
									$command_return_data = array();

									$adminService->serviceCmd($service, $service_command);
									$tool_gl_sent = true;
									if (!$adminService->waitCallback())
									{
										nt_common_add_debug('Error while waiting for callback on service \''. $service .'\' for command : '. $service_command);
										$tool_gl_result = array('Sent, but the service gave no answer.');
									}
									else
									{
										$tool_gl_result = tool_gl_parse_grade_change($command_return_data);
									}
								}
								else
								{
									nt_common_add_debug('promote refused: invalid service, guild or eid');
									$tool_gl_result = array('Refused: invalid service, guild or member, or the service is not on a shard you have access to.');
								}


							}

						case 'demote':

							if (($tool_services_gl == 'demote') && tool_admin_applications_check('tool_guild_locator_manage_members'))
							{
								$service		= isset($NELTOOL['GET_VARS']['servicealias']) ? $NELTOOL['GET_VARS']['servicealias'] : '';
								$guild_shard_id = isset($NELTOOL['GET_VARS']['guildshardid']) ? (int)$NELTOOL['GET_VARS']['guildshardid'] : 0;
								$guild_id		= isset($NELTOOL['GET_VARS']['guildid']) ? (int)$NELTOOL['GET_VARS']['guildid'] : 0;
								$member_eid		= isset($NELTOOL['GET_VARS']['eid']) ? $NELTOOL['GET_VARS']['eid'] : '';
								$member_grade	= isset($NELTOOL['GET_VARS']['grade']) ? $NELTOOL['GET_VARS']['grade'] : '';
								$csrf			= isset($NELTOOL['GET_VARS']['csrf']) ? $NELTOOL['GET_VARS']['csrf'] : '';

								$new_grade		= 'Member';
								if 		($member_grade == 'Officer')	$new_grade = 'Officer';
								elseif	($member_grade == 'Member')		$new_grade = 'Member';

								if (!nt_csrf_check($csrf))
								{
									nt_common_add_debug('demote refused: bad csrf token');
									$tool_gl_result = array('Refused: the link does not carry the token of this session (a page from before the last sign in?).');
								}
								else if (tool_main_valid_service_alias($service)
									&& $guild_shard_id > 0 && $guild_id > 0
									&& tool_main_valid_entity_id($member_eid)
									&& tool_main_check_services_allowed($adminService, $tool_shard_filters, array($service)))
								{
									// guildSetGrade <guildName|<shardId>:<guildId> <member eid> <grade>
									$service_command = 'guildSetGrade '. $guild_shard_id .':'. $guild_id .' '. $member_eid .' '. $new_grade;

									nt_log("Domain '$AS_Name' : '$service_command' on ". $service);

									$tpl->assign('tool_execute_result', '');
									$command_return_data = array();

									$adminService->serviceCmd($service, $service_command);
									$tool_gl_sent = true;
									if (!$adminService->waitCallback())
									{
										nt_common_add_debug('Error while waiting for callback on service \''. $service .'\' for command : '. $service_command);
										$tool_gl_result = array('Sent, but the service gave no answer.');
									}
									else
									{
										$tool_gl_result = tool_gl_parse_grade_change($command_return_data);
									}
								}
								else
								{
									nt_common_add_debug('demote refused: invalid service, guild or eid');
									$tool_gl_result = array('Refused: invalid service, guild or member, or the service is not on a shard you have access to.');
								}

							}

						case 'dumpguild':

							$service		= isset($NELTOOL['GET_VARS']['servicealias']) ? $NELTOOL['GET_VARS']['servicealias'] : '';
							$guild_shard_id	= isset($NELTOOL['GET_VARS']['guildshardid']) ? (int)$NELTOOL['GET_VARS']['guildshardid'] : 0;
							$guild_id		= isset($NELTOOL['GET_VARS']['guildid']) ? (int)$NELTOOL['GET_VARS']['guildid'] : 0;

							// a grade change is over, the redirect below shows the guild
							if (in_array($tool_gl_link_action, array('setleader', 'promote', 'demote'), true))
								break;
							if ($tool_gl_kept !== null)
								$tpl->assign('tool_guild_errors', $tool_gl_kept);

							if (($guild_shard_id > 0) && ($guild_id > 0) && tool_main_valid_service_alias($service)
								&& tool_main_check_services_allowed($adminService, $tool_shard_filters, array($service)))
							{
								$service_command = 'dumpGuild '. $guild_shard_id .':'. $guild_id;

								nt_log("Domain '$AS_Name' : '$service_command' on ". $service);

								$tpl->assign('tool_execute_result', '');
								$command_return_data = array();

								$adminService->serviceCmd($service, $service_command);
								if (!$adminService->waitCallback())
								{
									nt_common_add_debug('Error while waiting for callback on service \''. $service .'\' for command : '. $service_command);
								}
								else
								{
									// the locator displays a nice output, no need for the raw one
									//$tpl->assign('tool_execute_command', 	$service_command);
								}

								if (sizeof($command_return_data))
								{
									$tool_sub_services_gl = null;
									if		(isset($NELTOOL['POST_VARS']['subservices_gl']))	$tool_sub_services_gl = $NELTOOL['POST_VARS']['subservices_gl'];
									elseif	(isset($NELTOOL['GET_VARS']['subservices_gl']))		$tool_sub_services_gl = $NELTOOL['GET_VARS']['subservices_gl'];

									$guild_dump_data = tool_gl_parse_dump_guild($command_return_data);
									$tpl->assign('tool_guild_dump_data',	$guild_dump_data);
									$tpl->assign('tool_service',			$service);

									// view ingame guild forums
									if (tool_admin_applications_check('tool_guild_locator_manage_forums'))
									{
										if ($tool_sub_services_gl)
										{
											switch ($tool_sub_services_gl)
											{
												case 'viewthread':

													$view_forum_threadid		= isset($NELTOOL['GET_VARS']['threadid']) ? (int)$NELTOOL['GET_VARS']['threadid'] : 0;
													$view_forum_recoverable		= isset($NELTOOL['GET_VARS']['recoverable']) ? (int)$NELTOOL['GET_VARS']['recoverable'] : 0;

													if ($view_forum_threadid > 0)
													{
														$thread_name = ($view_forum_recoverable == 1 ? '_':'') .'thread_'. $view_forum_threadid .'.index';

														$view_thread_data_raw 		= tool_gl_view_forum($MFS_Web, $guild_shard_id, $guild_dump_data['guild_name'], $thread_name);
														$view_thread_data			= tool_gl_parse_thread_view($view_thread_data_raw);
														$tpl->assign('tool_guild_thread',	$view_thread_data);
													}

													break;

												case 'recoverthread':

													// State change over GET: same CSRF bar as the grade links.
													$csrf = isset($NELTOOL['GET_VARS']['csrf']) ? $NELTOOL['GET_VARS']['csrf'] : '';
													$recover_forum_threadid = isset($NELTOOL['GET_VARS']['threadid']) ? (int)$NELTOOL['GET_VARS']['threadid'] : 0;

													if (!nt_csrf_check($csrf))
													{
														nt_common_add_debug('recoverthread refused: bad csrf token');
														$tool_gl_result = array('Refused: the link does not carry the token of this session (a page from before the last sign in?).');
													}
													else if ($recover_forum_threadid > 0)
													{
														$recover_answer = tool_gl_view_forum($MFS_Web, $guild_shard_id, $guild_dump_data['guild_name'], $recover_forum_threadid, true);
														$tool_gl_sent = true;
														// the errors of tool_gl_view_forum, or the forum's own answer
														if (is_string($recover_answer) && ((strpos($recover_answer, 'CURL Error') === 0) || (strpos($recover_answer, 'MFS Web Host') !== false)))
															$tool_gl_result = array('Thread '. $recover_forum_threadid .' was not recovered: '. $recover_answer);
														else
															$tool_gl_result = array('Thread '. $recover_forum_threadid .': recovery sent to the forum.');
													}
													else
													{
														$tool_gl_result = array('Refused: no thread named.');
													}

													break;
											}
										}

										// the recovery ends in a redirect, which shows the forum
										if ($tool_gl_link_action === null)
										{
											$view_forum_data_raw 	= tool_gl_view_forum($MFS_Web, $guild_shard_id, $guild_dump_data['guild_name']);
											$view_forum_data		= tool_gl_parse_forum_view($view_forum_data_raw);

											if (is_array($view_forum_data))	$tpl->assign('tool_guild_forums', 		$view_forum_data);
											else							$tpl->assign('tool_guild_forums_error', $view_forum_data);
										}
									}
								}

							}

							break;

					}
				}

				if (isset($NELTOOL['GET_VARS']['eid']))
				{
					$locate_eid = $NELTOOL['GET_VARS']['eid'];

				}

				$status = $adminService->getStates();
				nt_common_add_debug($status);

				$domainServices		= tool_main_parse_status($status);

				$filteredServices	= array();
				reset($domainServices);
				foreach($domainServices as $aKey => $aService)
				{
					// we are only interested in EGS
					if ($aService['ShortName'] == 'EGS')
					{
						$filteredServices[] = $aService;
					}
				}

				$tpl->assign('tool_services_list',	$filteredServices);
			}
		}
	}

	// a link action ends here whatever happened above, no admin service and
	// no right for it included, so nothing is left without a word
	if ($tool_gl_link_action !== null)
	{
		if (empty($tool_gl_result))
			$tool_gl_result = array($tool_gl_sent
				? 'Sent, but the service gave no answer that this page reads.'
				: 'Not done: no admin service answered for this domain, the guild could not be read, or the action needs a right you do not have.');
		tool_gl_link_action_done($tool_gl_service, $tool_gl_shard_id, $tool_gl_guild_id, $tool_gl_result);
	}
	// the guild's lines show with its dump; without one (no guild, no admin
	// service, no answer, no domain) they show above the page's alerts
	if (($tool_gl_kept !== null) && !$tpl->get_template_vars('tool_guild_dump_data'))
		$tpl->assign('tool_gl_kept_text', implode(' ', $tool_gl_kept));

	$tpl->display('tool_guild_locator.tpl');

?>