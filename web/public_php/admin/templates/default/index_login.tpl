
{include file="page_header_light.tpl"}

<h2>Shard Administration Website</h2>

{if $tool_login_error}
<p><span class="alert">{$tool_login_error}</span></p>
{/if}

<table width="30%" border="0">
<form action="index.php" method="post">
	<tr>
		<td>Login:</td>
		<td><input type="text" name="nel_login"></td>
	</tr>
	<tr>
		<td>Password:</td>
		<td><input type="password" name="nel_passwd"></td>
	</tr>
	<tr>
		<td>&nbsp;</td>
		<td><input type="submit" name="action" value="login">
	</tr>
</form>
</table>

{include file="page_footer_light.tpl"}
