# Apollo backend setup

This directory is the local infrastructure foundation for the commercial-script
plan. It supplies a Windows-service-capable ASP.NET Core host, a PostgreSQL schema,
loopback-only health endpoints, local setup scripts, and self-contained publishing.

It does **not** yet expose account, publishing, download, device-transfer, lease,
or billing routes. Those routes require an authentication provider, domain/HTTPS
front end, signing keys, and authorization policies. Keeping them absent is safer
than exposing placeholder endpoints.

## Local layout

The prepared second-PC layout is:

```text
%LOCALAPPDATA%\Microsoft\dotnet\                 .NET 10 SDK
%LOCALAPPDATA%\ApolloServer\PostgreSQL\17.11\  PostgreSQL binaries
D:\ApolloServer\PostgreSQL\data\               database cluster
D:\ApolloServer\packages\                      immutable package objects
D:\ApolloServer\backups\                       local backup staging only
D:\ApolloServer\secrets\                       current-user DPAPI secrets
D:\ApolloServer\logs\                          local server logs
```

PostgreSQL and Kestrel listen on `127.0.0.1` only. No firewall rule or public
listener is created. The database uses SCRAM authentication and separate
`postgres` and `apollo_backend` credentials. Plaintext credentials are neither
written to the repository nor printed by the setup scripts.

## Initialize and run

From this directory in PowerShell:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\Initialize-LocalServer.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\Start-LocalServer.ps1
```

Then check:

```powershell
Invoke-RestMethod http://127.0.0.1:5078/health/live
Invoke-RestMethod http://127.0.0.1:5078/health/ready
```

Create a self-contained Windows build with:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\Publish-Server.ps1
```

Run that published build in the background for local testing with:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\Start-PublishedServer.ps1 -Background
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\Stop-PublishedServer.ps1
```

The background launcher records and validates the exact published process ID
before the stop script acts. It does not configure restart-on-boot; that belongs
to the later dedicated Windows-service deployment.

## Before public or unattended operation

Do not point a tunnel or router at port 5078 yet. The remaining deployment work is:

1. Choose the authentication provider and native-app PKCE flow.
2. Choose the domain and TLS/tunnel arrangement.
3. Create dedicated Windows service identities and re-protect production secrets
   for those identities; the local DPAPI files are intentionally current-user-only.
4. Register PostgreSQL and the self-contained backend as automatic Windows services.
5. Configure off-machine encrypted backups for both PostgreSQL and package objects,
   then prove a restore.
6. Keep release-signing and license-signing private keys off the public web host.

The current `D:\ApolloServer\backups` directory is only staging space and is not an
off-machine backup.
