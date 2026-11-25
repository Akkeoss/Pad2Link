# Exports the HCI packets of a Windows Bluetooth trace (wpr, BluetoothStack.wprp) to a TSV file
# for tools/bt-trace/hci_decode.py. Usage: export_hci.ps1 <trace.etl> <out.tsv>
param([Parameter(Mandatory = $true)][string]$Etl, [Parameter(Mandatory = $true)][string]$Out)
$w = [System.IO.StreamWriter]::new($Out)
Get-WinEvent -Path $Etl -Oldest -ErrorAction SilentlyContinue | Where-Object { $_.ProviderName -eq 'Microsoft-Windows-BTH-BTHPORT' } | ForEach-Object {
    $xml = [xml]$_.ToXml()
    $d = @{}
    $xml.Event.EventData.Data | ForEach-Object { $d[$_.Name] = $_.'#text' }
    $w.WriteLine($_.TimeCreated.ToString('HH:mm:ss.ffffff') + "`t" + $_.Id + "`t" + $d['BIP_Type'] + "`t" + $d['BIP_DataLen'] + "`t" + $d['BIP_Data'])
}
$w.Close()
