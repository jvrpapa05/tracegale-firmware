# A customer portal runs Tracegale through its API

**Headline:** Another program can sign up a customer, add their people and projects, and remove them again, with no one in the web app.
It uses a service token, which is refused by every call that reaches a fleet. The commands in the documentation are the ones tested.

## What was tested

Whether a business can run Tracegale from its own systems, and whether the token it uses is as limited as we say.

## The setup

[The test machine](README.md#the-test-machine), with a new server started from nothing with Docker Compose, and version 1.0.0-rc.11.

## Results

On the real server, over HTTPS:

| Check | Result |
|---|---|
| The two commands in [Sign up a customer](../server/api.md#sign-up-a-customer), run exactly as printed | The organization, its project and its first administrator are made |
| The first command sent twice | Refused the second time. Nothing is made twice |
| Reading devices, logs, releases, crashes, the audit log and accounts with the service token | Refused, all six |
| Changing a server administrator with it | Refused |
| Deleting a project, and its organization, with a device in it | Refused, both |
| The same, once the device is deleted | Done |
| Using the token after it's revoked | Refused at once |
| The audit log | Has all the token did, under its name |

In the server's own tests:

| Check | Result |
|---|---|
| Every API route that isn't about organizations, projects or members, with a service token | Refused, all 47 |
| Each route with each role | Allowed or refused as the written policy says |
| An administrator reaching another organization's projects or members | Refused |
| The API reference against the server | All 59 calls are in it, with the right role and token, and the answers have the same fields |

## What it doesn't show

- No outside portal has used it yet.
- How many organizations one server holds well wasn't measured.
- A service token can make an administrator's account, and whoever logs in with that can reach the fleet. The token has to be guarded like
  a server administrator's password.

## How to repeat it

With the server's source: `check_customers` in `server/test/e2e_compose.py` has the checks on the real server, and
`server/internal/admin/tenancy_test.go` and `openapi_test.go` the rest.
