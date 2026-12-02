<?php
	/////////////////////////////////////////////////////////////////
	// WARNING : this is a generated file, don't change it !
	/////////////////////////////////////////////////////////////////

	require_once('nel_message.php');

	class CAdminServiceWeb extends CCallbackClient
	{

		function globalCmd($command)
		{
			$msg = new CMessage;
			$msg->setName("GCMD");


			$msg->serialString($command);

			return parent::sendMessage($msg);


		}

		function controlCmd($serviceAlias, $command)
		{
			$msg = new CMessage;
			$msg->setName("CCMD");


			$msg->serialString($serviceAlias);
				$msg->serialString($command);

			return parent::sendMessage($msg);


		}

		function serviceCmd($serviceAlias, $command)
		{
			$msg = new CMessage;
			$msg->setName("SCMD");


			$msg->serialString($serviceAlias);
				$msg->serialString($command);

			return parent::sendMessage($msg);


		}

		function getShardOrders()
		{
			$msg = new CMessage;
			$msg->setName("GSO");



			$ret = "";
			$ret = parent::sendMessage($msg);
			if ($ret == false)
			{
				// error during send
				$this->invokeError("getShardOrders", "Error in 'sendMessage'");
				return false;
			}

			$retMsg = parent::waitMessage();
			// test the message that was just received, not the send result:
			// a timeout returns false and reading MsgName off it is fatal
			if ($retMsg == false)
			{
				// error during send
				$this->invokeError("getShardOrders", "Error in 'waitMessage'");
				return false;
			}
			if (!($retMsg->MsgName === "R_GSO"))
			{
				// error during send
				$this->invokeError("getShardOrders", "Invalid response, awaited 'R_GSO', received '".$retMsg->MsgName."'");
				return false;
			}

			// serial the return value
						$nbElem = 0;
			$retMsg->serialUInt32($nbElem);
			// each element takes at least the 4 bytes of its length: a count
			// beyond what is left of the message would loop and fill memory
			if ($nbElem > $retMsg->remaining() / 4)
			{
				$this->invokeError(__FUNCTION__, "Invalid response, ". $nbElem ." elements announced in ". $retMsg->remaining() ." bytes");
				return false;
			}
			$retValue = array();
			for ($i=0; $i<$nbElem;$i++)
			{
				// an earlier element may have taken the rest of the message:
				// stop rather than read past its end for every element left
				if ($retMsg->remaining() < 4)
				{
					$this->invokeError(__FUNCTION__, "Invalid response, the message ends at element ". $i ." of ". $nbElem);
					return false;
				}
				$retMsg->serialString($item);
				$retValue[] = $item;
			}


			// return the return value
			return $retValue;


		}

		function getStates()
		{
			$msg = new CMessage;
			$msg->setName("GS");



			$ret = "";
			$ret = parent::sendMessage($msg);
			if ($ret == false)
			{
				// error during send
				$this->invokeError("getStates", "Error in 'sendMessage'");
				return false;
			}

			$retMsg = parent::waitMessage();
			// test the message that was just received, not the send result:
			// a timeout returns false and reading MsgName off it is fatal
			if ($retMsg == false)
			{
				// error during send
				$this->invokeError("getStates", "Error in 'waitMessage'");
				return false;
			}
			if (!($retMsg->MsgName === "R_GS"))
			{
				// error during send
				$this->invokeError("getStates", "Invalid response, awaited 'R_GS', received '".$retMsg->MsgName."'");
				return false;
			}

			// serial the return value
						$nbElem = 0;
			$retMsg->serialUInt32($nbElem);
			// each element takes at least the 4 bytes of its length: a count
			// beyond what is left of the message would loop and fill memory
			if ($nbElem > $retMsg->remaining() / 4)
			{
				$this->invokeError(__FUNCTION__, "Invalid response, ". $nbElem ." elements announced in ". $retMsg->remaining() ." bytes");
				return false;
			}
			$retValue = array();
			for ($i=0; $i<$nbElem;$i++)
			{
				// an earlier element may have taken the rest of the message:
				// stop rather than read past its end for every element left
				if ($retMsg->remaining() < 4)
				{
					$this->invokeError(__FUNCTION__, "Invalid response, the message ends at element ". $i ." of ". $nbElem);
					return false;
				}
				$retMsg->serialString($item);
				$retValue[] = $item;
			}


			// return the return value
			return $retValue;


		}

		function getHighRezGraph($varAddr, $startDate, $endDate, $milliStep)
		{
			$msg = new CMessage;
			$msg->setName("GHRG");


			$msg->serialString($varAddr);
				$msg->serialUint32($startDate);
				$msg->serialUint32($endDate);
				$msg->serialUint32($milliStep);

			$ret = "";
			$ret = parent::sendMessage($msg);
			if ($ret == false)
			{
				// error during send
				$this->invokeError("getHighRezGraph", "Error in 'sendMessage'");
				return false;
			}

			$retMsg = parent::waitMessage();
			// test the message that was just received, not the send result:
			// a timeout returns false and reading MsgName off it is fatal
			if ($retMsg == false)
			{
				// error during send
				$this->invokeError("getHighRezGraph", "Error in 'waitMessage'");
				return false;
			}
			if (!($retMsg->MsgName === "R_GHRG"))
			{
				// error during send
				$this->invokeError("getHighRezGraph", "Invalid response, awaited 'R_GHRG', received '".$retMsg->MsgName."'");
				return false;
			}

			// serial the return value
						$nbElem = 0;
			$retMsg->serialUInt32($nbElem);
			// each element takes at least the 4 bytes of its length: a count
			// beyond what is left of the message would loop and fill memory
			if ($nbElem > $retMsg->remaining() / 4)
			{
				$this->invokeError(__FUNCTION__, "Invalid response, ". $nbElem ." elements announced in ". $retMsg->remaining() ." bytes");
				return false;
			}
			$retValue = array();
			for ($i=0; $i<$nbElem;$i++)
			{
				// an earlier element may have taken the rest of the message:
				// stop rather than read past its end for every element left
				if ($retMsg->remaining() < 4)
				{
					$this->invokeError(__FUNCTION__, "Invalid response, the message ends at element ". $i ." of ". $nbElem);
					return false;
				}
				$retMsg->serialString($item);
				$retValue[] = $item;
			}


			// return the return value
			return $retValue;


		}


		function waitCallback()
		{
			$message = parent::waitMessage();

			if ($message == false)
				return false;

			switch($message->MsgName)
			{
			case "CMDR":
				$this->commandResult_skel($message);
				break;
			default:
				return false;
			}

			return true;
		}


		function commandResult_skel(&$message)
		{
$message->serialString($serviceAlias);
	$message->serialString($result);

			$this->commandResult($serviceAlias, $result);
		}


		/////////////////////////////////////////////////////////////////
		// Copy paste this part of code in your derived class
		//	and implement code to ract to incoming message
		/////////////////////////////////////////////////////////////////

		function commandResult($serviceAlias, $result)
		{
		}

	}
?>
