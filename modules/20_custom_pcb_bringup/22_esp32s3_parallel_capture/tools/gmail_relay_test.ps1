
param(
    [switch]$AttachJpeg
)

$ErrorActionPreference = "Stop"

Write-Host ""
Write-Host "ESP32-S3 Gmail Relay Test"
Write-Host "------------------------"

# Read the deployed Google Apps Script URL.
$url = Read-Host "Enter your Apps Script Web App URL"

# Only accept the official deployed Apps Script endpoint.
if ($url -notmatch '^https://script\.google\.com/macros/s/[^/]+/exec$') {
    Write-Host "ERROR: Expected an Apps Script URL ending in /exec"
    exit 1
}

# Read the private token without displaying it.
$secureToken = Read-Host "Enter DEVICE_TOKEN" -AsSecureString

$ptr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR(
    $secureToken
)

try {
    $token = [Runtime.InteropServices.Marshal]::PtrToStringBSTR(
        $ptr
    )
}
finally {
    [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($ptr)
}

# Build the request.
if ($AttachJpeg) {

    $imagePath = Join-Path $PSScriptRoot "..\assets\test.jpg"

    $imageBytes = [System.IO.File]::ReadAllBytes($imagePath)

    $encodedImage = [Convert]::ToBase64String($imageBytes)

    $request = @{
        token = $token
        type = "image"
        jpeg_base64 = $encodedImage
    }

    Write-Host "Request type: JPEG attachment"
    Write-Host "JPEG size: $($imageBytes.Length) bytes"
    Write-Host "Base64 size: $($encodedImage.Length) characters"

} else {

    $request = @{
        token = $token
        type = "test"
    }

    Write-Host "Request type: Plain email"
}

$json = $request | ConvertTo-Json -Depth 5 -Compress

Write-Host "Sending HTTPS POST request..."

try {

    $response = Invoke-RestMethod `
        -Uri $url `
        -Method POST `
        -ContentType "application/json" `
        -Body ([System.Text.Encoding]::UTF8.GetBytes($json)) `
        -TimeoutSec 60 `
        -ErrorAction Stop

    if ($response -is [string]) {
        $response = $response | ConvertFrom-Json
    }

    if ($response.ok -eq $true) {

        Write-Host "Gmail relay: SUCCESS"
        Write-Host "Message: $($response.message)"

    } else {

        Write-Host "Gmail relay: FAILED"
        Write-Host "Error: $($response.error)"
    }

}
catch {

    Write-Host "HTTPS request failed."

    if ($_.Exception.Response) {
        Write-Host "HTTP status: $([int]$_.Exception.Response.StatusCode)"
    } else {
        Write-Host "Error type: $($_.Exception.GetType().Name)"
    }
}
finally {
    $token = $null
    $json = $null
}
