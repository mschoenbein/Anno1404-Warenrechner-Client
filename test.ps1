# Asks the finished program like a browser does: .\test.ps1 path\to\Anno1404WarenrechnerClient.exe
param([Parameter(Mandatory)][string]$Program)

$client = Start-Process $Program -PassThru
Start-Sleep 2
try {
    $connection = New-Object Net.Sockets.TcpClient '127.0.0.1', 14041
    Start-Sleep 5   # Chrome connects first and sends the request once the user has allowed it
    $stream = $connection.GetStream()
    $request = [Text.Encoding]::ASCII.GetBytes("GET /residents HTTP/1.1`r`nOrigin: https://www.anno1404-rechner.de`r`n`r`n")
    $stream.Write($request, 0, $request.Length)
    $answer = (New-Object IO.StreamReader $stream).ReadToEnd()
    if (-not $answer.EndsWith('{"error":"game_not_running"}')) { throw "Unexpected answer: '$answer'" }
    'ok   answers a request that comes late'
} finally {
    $client.Kill()
}
