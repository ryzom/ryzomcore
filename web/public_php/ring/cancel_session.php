<?php
	require_once('../tools/validate_cookie.php');
	include_once('../login/config.php');
	include_once('../tools/domain_info.php');
	include_once('ring_session_manager_itf.php');

	
	class CancelSessionCb extends CRingSessionManagerWeb
	{
		function invokeResult($userId, $resultCode, $resultString)
		{
			global $step, $rsmProxy, $rsmSkel, $userId, $callbackClient;
			
			if ($resultCode != 0)
			{
				echo "<h1>Error ".htmlspecialchars($resultCode, ENT_QUOTES)." : '".htmlspecialchars($resultString, ENT_QUOTES)."' will trying to cancel the session ".htmlspecialchars($_POST["sessionId"], ENT_QUOTES)."</h1>";
				echo '<p><p><a href="'.ringStartPage().'">Back to menu</a>';
			}
			else
			{
				// ok, the session is closed (or almost to close)
				echo "<h1>Session ".htmlspecialchars($_POST["sessionId"], ENT_QUOTES)." has been cancelled</h1>";
			}
		}
	}

	$domainId = -1;
	if (!validateCookie($userId, $domainId, $charId))
	{
		echo "Invalid cookie !";
		die();
	}
	else
	{
		// Cancel is a state change: only from a form of the Ring pages, so
		// neither a navigation nor another site's form can cancel a session
		// with only the ryzomId cookie.
		requireRingFormPost();
		if (!isset($_POST['sessionId']))
		{
			echo "Missing sessionId";
			die();
		}
		$domainInfo = getDomainInfo($domainId);
		$addr = explode(":", $domainInfo["session_manager_address"]);
		$RSMHost = $addr[0];
		$RSMPort = $addr[1];

		// ask to start the session
		$cancelSessionCb = new CancelSessionCb;
		$res = "";
		$cancelSessionCb->connect($RSMHost, $RSMPort, $res);
		$cancelSessionCb->cancelSession($charId, intval($_POST["sessionId"]));

		// wait the the return message
		$cancelSessionCb->waitCallback();
	}
?>
<p><a href="<?php echo ringStartPage(); ?>">Return to main</a> </p>
