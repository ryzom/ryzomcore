
{if !$iPhone}

<br><br>

<br>

{* DEBUG INFORMATION *}

{if $NELTOOL_DEBUG != null}
<hr size="1">
<pre>DEBUG
{php}
global $nel_debug;
// the lines quote queries, posted values and what the services answered
foreach ($nel_debug as $dbgline) echo " • ". htmlspecialchars((string)$dbgline, ENT_QUOTES | ENT_SUBSTITUTE) ."\n";
{/php}</pre>
{/if}

{/if}

</body>
</html>
