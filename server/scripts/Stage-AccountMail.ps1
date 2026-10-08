[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Root)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\AccountMailSetup.Common.ps1"
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
$form=$null; $secure=$null
try {
    $Root=Assert-MailSetupRoot $Root
    $form=[Windows.Forms.Form]::new(); $form.Text='SleetVision private email setup'
    $form.ClientSize=[Drawing.Size]::new(580,235); $form.StartPosition='CenterScreen'
    $form.FormBorderStyle='FixedDialog'; $form.MaximizeBox=$false; $form.MinimizeBox=$false
    $label=[Windows.Forms.Label]::new(); $label.Location=[Drawing.Point]::new(18,15); $label.Size=[Drawing.Size]::new(544,92)
    $label.Text="Paste the Resend SENDING-ONLY key restricted to mail.sleetvision.com.`r`nIt stays encrypted under your Windows account, outside Git.`r`nSave and test sends one harmless message to Resend's test address.`r`nThis does NOT change/restart the backend or enable public hosting."
    $box=[Windows.Forms.TextBox]::new(); $box.Location=[Drawing.Point]::new(18,112); $box.Size=[Drawing.Size]::new(544,26)
    $box.UseSystemPasswordChar=$true; $box.MaxLength=256; $box.ShortcutsEnabled=$true
    $save=[Windows.Forms.Button]::new(); $save.Text='Save and test'; $save.Location=[Drawing.Point]::new(314,168); $save.Size=[Drawing.Size]::new(120,34); $save.DialogResult='OK'
    $cancel=[Windows.Forms.Button]::new(); $cancel.Text='Cancel'; $cancel.Location=[Drawing.Point]::new(446,168); $cancel.Size=[Drawing.Size]::new(116,34); $cancel.DialogResult='Cancel'
    $form.Controls.AddRange(@($label,$box,$save,$cancel)); $form.AcceptButton=$save; $form.CancelButton=$cancel
    if($form.ShowDialog() -ne [Windows.Forms.DialogResult]::OK){Write-Output 'Cancelled. No mail credential stored or test message sent.';exit 2}
    $secure=ConvertTo-SecureString $box.Text.Trim() -AsPlainText -Force; $box.Clear()
    $directory=Save-PendingMailCredential $Root $secure
    $result=Test-PendingMailProvider $secure
    [IO.File]::WriteAllText((Join-Path $directory 'provider-test.json'),($result|ConvertTo-Json))
    if($result.accepted){$status='Credential stored encrypted. Resend accepted the simulated test. Real inbox delivery and backend activation are still pending.'}
    else{$status='Credential stored encrypted, but the provider test did not pass (HTTP '+$result.httpStatus+'). No backend changes were made. Check domain verification/key permissions in Resend.'}
    Write-Output $status
    [Windows.Forms.MessageBox]::Show($status,'SleetVision email setup',[Windows.Forms.MessageBoxButtons]::OK,[Windows.Forms.MessageBoxIcon]::Information)|Out-Null
    if(!$result.accepted){exit 1}
} catch {
    Write-Output 'Email setup did not finish. No live backend configuration, keys or services were changed. Secret/error details were not printed.'
    [Windows.Forms.MessageBox]::Show('Setup did not finish. Check the key format and protected staging path. Do not paste the key into chat.','SleetVision email setup')|Out-Null
    exit 1
} finally {if($secure){$secure.Dispose()};if($form){$form.Dispose()}}
exit 0
