<?php

	function tool_gl_parse_dump_guild_list($data)
	{
		$guild_data = array();

		reset($data);
		foreach($data as $egs_data)
		{
			$service_name = 'n/a';

			reset($egs_data);
			foreach($egs_data as $egs_line)
			{
				$egs_line = trim($egs_line);
				if (ereg("^===\[ Service ([^\ ]+) returned \]===$", $egs_line, $eregs))
				{
					$service_name = $eregs[1];
				}
				elseif (ereg("^id = ([^\ ]+)\:([^\ ]+) \(Local\) ([^\ ]+), name = '([^\']+)', ([^\ ]+) members$", $egs_line, $eregs))
				{
					$guild_data[] = array(	'service'		=>	$service_name,
											'shardid'		=>	$eregs[1],
											'guildid'		=>	$eregs[2],
											'name'			=>	$eregs[4],
											'guildeid'		=>	$eregs[3],
											'members'		=>	$eregs[5],
											);
				}
			}
		}

		return $guild_data;
	}

	function tool_gl_parse_dump_guild($data)
	{
		$guild_data = array();

		// this command can only handle 1 guild
		if (is_array($data) && (sizeof($data) == 1))
		{
			$data = $data[0];

			reset($data);
			foreach($data as $egs_line)
			{
				$egs_line = trim($egs_line);
				if (ereg("^===\[ Service ([^\ ]+) returned \]===$", $egs_line, $eregs))
				{
					$guild_data['service_name'] = $eregs[1];
				}
				elseif (ereg("^<GUILD_DUMP> Guild id: ([^\ ]+)\:([^\ ]+) \(Local\), name: '([^\']+)', eid: ([^\ ]+)$", $egs_line, $eregs))
				{
					$guild_data['shard_id']		= $eregs[1];
					$guild_data['guild_id']		= $eregs[2];
					$guild_data['guild_name']	= $eregs[3];
					$guild_data['guild_eid']	= $eregs[4];
				}
				elseif (ereg("^Description: '([^\']+)'$", $egs_line, $eregs))
				{
					$guild_data['guild_description'] = $eregs[1];
				}
				elseif (ereg("^Money: ([^\ ]+)$", $egs_line, $eregs))
				{
					$guild_data['guild_money']	= $eregs[1];
				}
				elseif (ereg("^Creation date: ([^\ ]+)$", $egs_line, $eregs))
				{
					$guild_data['guild_creation'] = $eregs[1];
				}
				elseif (ereg("^Race: ([^\ ]+)$", $egs_line, $eregs))
				{
					$guild_data['guild_race'] = $eregs[1];
				}
				elseif (ereg("^Nb of members: ([^\ ]+)$", $egs_line, $eregs))
				{
					$guild_data['members_count'] = $eregs[1];
				}
				elseif (ereg("^Nb of members with grade 'Leader': ([^\ ]+)$", $egs_line, $eregs))
				{
					$guild_data['members_leader_count']	= $eregs[1];
				}
				elseif (ereg("^Nb of members with grade 'HighOfficer': ([^\ ]+)$", $egs_line, $eregs))
				{
					$guild_data['members_highofficier_count'] = $eregs[1];
				}
				elseif (ereg("^Nb of members with grade 'Officer': ([^\ ]+)$", $egs_line, $eregs))
				{
					$guild_data['members_officer_count'] = $eregs[1];
				}
				elseif (ereg("^Nb of members with grade 'Member': ([^\ ]+)$", $egs_line, $eregs))
				{
					$guild_data['members_member_count']	= $eregs[1];
				}
				elseif (ereg("^Member '([^\ ]+)\(([^\ ]+)\)' ([^\ ]+), index: ([^\ ]+), grade: ([^\ ]+), enter time: ([^\ ]+)$", $egs_line, $eregs))
				{
					$member = array('name'		=> $eregs[1],
									'shard'		=> $eregs[2],
									'eid'		=> $eregs[3],
									'index'		=> $eregs[4],
									'grade'		=> $eregs[5],
									'entertime'	=> $eregs[6]);

					$guild_data[$eregs[5]][] = $member;
				}
				elseif (ereg("^Owned Outpost: alias (\([^\ ]+\)), name '([^\ ]+)', sheet '([^\ ]+)'$", $egs_line, $eregs))
				{
					$outpost = array(	'alias'	=> $eregs[1],
										'name'	=> $eregs[2],
										'sheet'	=> $eregs[3]);

					$guild_data['outposts'][] = $outpost;
				}
				elseif (ereg("^Challenged Outpost: alias (\([^\ ]+\)), name '([^\ ]+)', sheet '([^\ ]+)'$", $egs_line, $eregs))
				{
					$outpost = array(	'alias'	=> $eregs[1],
										'name'	=> $eregs[2],
										'sheet'	=> $eregs[3]);

					$guild_data['challenged_outposts'][] = $outpost;
				}


			}
		}

		return $guild_data;
	}

	function tool_gl_parse_grade_change($data)
	{
		nt_common_add_debug($data);

		//Member 'Duff(too)' now has grade 'HighOfficer'
		//Cannot set 'Duff(too)' as 'HighOfficer' because max count for this grade (1) has been reached

		$guild_data = null;

		if (is_array($data) && (sizeof($data) == 1))
		{
			$data = $data[0];

			reset($data);
			foreach($data as $egs_line)
			{
				$egs_line = trim($egs_line);

				if (ereg("^Member '([^\ ]+)\(([^\ ]+)\)' now has grade '([^\ ]+)'$", $egs_line, $eregs))
				{
					$guild_data[] = "Member ". $eregs[1] ."  has now the grade of ". $eregs[3] ."!";
				}
				elseif (ereg("^Cannot set '([^\ ]+)\(([^\ ]+)\)' as '([^\ ]+)' because max count for this grade \(([^\ ]+)\) has been reached$", $egs_line, $eregs))
				{
					$guild_data[] = "Could not change grade of member ". $eregs[1] ." to ". $eregs[3] ." (grade is full)";
				}
			}
		}

		return $guild_data;
	}

	function tool_gl_view_forum($host,$shard,$guild,$thread=null,$recover=null)
	{
		$ch = curl_init();

		if (trim($host) == "") return "No MFS Web Host Configured for this domain!";

		// Host comes from domain config; still refuse characters that would
		// leave the authority part of the URL. Parameters must be encoded
		// so guild/shard/thread cannot inject extra form fields.
		$host = trim((string)$host);
		if (!preg_match('/^[A-Za-z0-9._:-]+$/D', $host))
			return "Invalid MFS Web Host for this domain!";

		$url = "https://". $host ."/admin.php";

		// The MFS web endpoint historically accepted a hard-coded support
		// identity with no password. Prefer a service token from config when
		// one is set; otherwise keep the legacy login name only (operators
		// who still rely on that protocol) but never follow redirects off the
		// configured host.
		$mfs_login = (defined('NELTOOL_MFS_USER_LOGIN') && NELTOOL_MFS_USER_LOGIN !== '')
			? NELTOOL_MFS_USER_LOGIN
			: 'support';
		$params = array(
			'user_login' => (string)$mfs_login,
			'shard' => (string)$shard,
			'forum' => (string)$guild,
		);
		if (defined('NELTOOL_MFS_SERVICE_TOKEN') && NELTOOL_MFS_SERVICE_TOKEN !== '')
			$params['service_token'] = NELTOOL_MFS_SERVICE_TOKEN;

		if ($thread !== null && $recover === null)
		{
			$params['thread'] = (string)$thread;
		}
		elseif ($recover !== null && $thread !== null)
		{
			$params['recover_thread'] = (string)$guild;
			$params['recover_threadthread'] = (string)$thread;
		}

		$uri_params = http_build_query($params, '', '&');

		nt_common_add_debug("curling '$url' with forum proxy params");

		curl_setopt($ch, CURLOPT_URL, $url);
		curl_setopt($ch, CURLOPT_POST, 1);
		curl_setopt($ch, CURLOPT_POSTFIELDS, $uri_params);
		curl_setopt($ch, CURLOPT_RETURNTRANSFER, 1); // 0 = debug , 1 = normal
		// Do not follow redirects: a compromised MFS host must not steer the
		// admin tool's credentialed POST at a different origin.
		curl_setopt($ch, CURLOPT_FOLLOWLOCATION, 0);
		curl_setopt($ch, CURLOPT_NOPROGRESS, 0);
		curl_setopt($ch, CURLOPT_USERAGENT, "Mozilla/4.0 (compatible; MSIE 5.01; Windows NT 5.0)");
		curl_setopt($ch, CURLOPT_HEADER, 1); // has to be 1 due to using redirections
		curl_setopt($ch, CURLOPT_TIMEOUT, 120);
		curl_setopt($ch, CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
		curl_setopt($ch, CURLOPT_REDIR_PROTOCOLS, 0);

		ob_start();
		$curlOutput	= curl_exec ($ch);
		ob_end_clean();

		$curlError	= curl_errno($ch);
		if ($curlError != 0)
		{
			$outp		= "CURL Error [ $curlError ] : ". curl_error($ch);
		}
		else
		{
			$curlData 	= tool_gl_CurlParseResponse($curlOutput);
			$outp		= $curlData[2];
		}

		curl_close ($ch);

		return $outp;
	}


	function tool_gl_CurlParseResponse($response)
	{
		/*
		returns an array in the following format which varies depending on headers returned

		[0] => the HTTP error or response code such as 404
		[1] => Array
		(
		[Date] => Wed, 28 Apr 2004 23:29:20 GMT
		[Set-Cookie] => COOKIESTUFF
		[Expires] => Thu, 01 Dec 1994 16:00:00 GMT
		[Content-Type] => text/html
		)
		[2] => Response body (string)
		*/

		do
		{
			list($response_headers,$response) = explode("\r\n\r\n",$response,2);
			$response_header_lines = explode("\r\n",$response_headers);

			// first line of headers is the HTTP response code
			$http_response_line = array_shift($response_header_lines);
			if (preg_match('@^HTTP/[0-9]\.[0-9] ([0-9]{3})@',$http_response_line, $matches))
			{
				$response_code = $matches[1];
			}
			else
			{
				$response_code = "Error";
			}
		}
		while ((substr($response_code, 0,1) == "1") || (substr($response_code, 0,1) == "3"));

		$response_body = $response;

		// put the rest of the headers in an array
		$response_header_array = array();
		foreach ($response_header_lines as $header_line)
		{
			list($header,$value) = explode(': ',$header_line,2);
			$response_header_array[$header] = $value;
		}

		return array($response_code,$response_header_array,$response_body);
	}

	function tool_gl_parse_forum_view($data)
	{
		if (strpos($data,'Warning') !== false)
		{
			$result = 'Failed to open forums!';
		}
		else
		{
			$data = explode("\n",$data);
			$result = array();

			reset($data);
			foreach($data as $line)
			{
				$line = trim($line);
				if (ereg("^FILE:thread\_([[:digit:]]+)\.index$",$line,$regs))
				{
					$result[] = array(	"raw" 		=> $line,
										"file"		=> 'thread_'. $regs[1] .'.index',
										"thread"	=> $regs[1],
										"recover"	=> 0);
				}
				elseif (ereg("^FILE:\_thread\_([[:digit:]]+)\.index$",$line,$regs))
				{
					$result[] = array(	"raw" 		=> $line,
										"file"		=> '_thread_'. $regs[1] .'.index',
										"thread"	=> $regs[1],
										"recover"	=> 1);
				}
			}
		}


		return $result;
	}

	function tool_gl_parse_thread_view($data)
	{
/*
SUPPORT MODE!-- THREAD Elementals of Atys thread_0.index
TOPIC: Guild Website  SUBMIT: Scar
AUTHOR: Scar DATE: &lt;i&gt;date#06/10/06&lt;/i&gt; 01:34 POST: is at http://www.elementals-of-atys.com
AUTHOR: Scorp DATE: &lt;i&gt;date#06/10/06&lt;/i&gt; 03:56 POST: can we please make sure that we all register there asap please, communication is going to be vital to this guild, I will get vent or TS setup in a few days,
-- END THREAD Elementals of Atys thread_0.index
*/
		if (strpos($data,'Warning') !== false)
		{
			$result = 'Failed to open thread!';
		}
		else
		{
			$data = explode("\n",$data);
			$result = array();

			reset($data);
			foreach($data as $line)
			{
				$line = trim($line);
				if (ereg("^SUPPORT.*THREAD (.*) ([\_]?thread\_[[:digit:]]+\.index)$",$line,$regs))
				{
					$result['header'] = array(	'raw'	=> $line,
												'guild'	=> $regs[1],
												'file'	=> $regs[2]);
				}
				elseif (ereg("^TOPIC: (.*) SUBMIT: (.*)$",$line,$regs))
				{
					$result['topic'] = array(	'raw'	=> $line,
												'topic'	=> nl2br($regs[1]),
												'who'	=> $regs[2]);
				}
				elseif (ereg("^AUTHOR: ([^\ ]+) DATE: ([^\ ]+ [[:digit:]]{2}\:[[:digit:]]{2}) POST: (.*)$",$line,$regs))
				{
					$result['data'][] = array(	'raw'	=> $line,
												'who'	=> $regs[1],
												'date'	=> $regs[2],
												'post'	=> nl2br($regs[3]));
				}
			}
		}


		return $result;
	}

	function tool_gl_recover_thread($shard, $forum, $thread)
	{
	}

	/*
	 * The actions that links run (grade changes, recovering a forum thread)
	 * end in a redirect to the guild's own page, and what happened is kept
	 * for that page: shown there once, on that guild's page only, and not
	 * after a minute.
	 */
	function tool_gl_result_key($service, $guild_shard_id, $guild_id)
	{
		return strtolower((string)$service) .':'. (int)$guild_shard_id .':'. (int)$guild_id;
	}

	function tool_gl_link_action_done($service, $guild_shard_id, $guild_id, $lines)
	{
		// the result is kept for the page the browser is sent to: the guild's,
		// or the page without a guild when the link names no valid guild
		$guild_page = 'tool_guild_locator.php';
		$result_key = tool_gl_result_key('', 0, 0);
		if (($guild_shard_id > 0) && ($guild_id > 0) && tool_main_valid_service_alias($service))
		{
			$guild_page .= '?services_gl=dumpguild&servicealias='. urlencode($service) .'&guildshardid='. (int)$guild_shard_id .'&guildid='. (int)$guild_id;
			$result_key = tool_gl_result_key($service, $guild_shard_id, $guild_id);
		}

		nt_auth_set_session_var('tool_guild_result', array(
			'guild'	=> $result_key,
			'time'	=> time(),
			'lines'	=> $lines));
		header('Location: '. NELTOOL_SITEBASE . $guild_page, true, 303);
		exit();
	}

	function tool_gl_take_result($service, $guild_shard_id, $guild_id)
	{
		$result = nt_auth_get_session_var('tool_guild_result');
		if (!is_array($result) || !isset($result['guild'], $result['time'], $result['lines'])
			|| ($result['guild'] !== tool_gl_result_key($service, $guild_shard_id, $guild_id)))
			return null;

		nt_auth_unset_session_var('tool_guild_result');
		if ((time() - (int)$result['time']) > 60)
			return null;
		return $result['lines'];
	}

?>