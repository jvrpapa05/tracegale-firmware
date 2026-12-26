# What leaves the server: alerts by email, and single sign-on

**Headline:** an email reaches people within a minute or so after a device counts as silent, once, also when the mail server had been down. Someone who follows its link signs in at the company's
own provider and lands on the device's page. The server that holds the fleet's keys has no way out itself.

## What was tested

Tracegale's server holds the keys that every device trusts, so its container has no route to any other network. A small container beside it has one, and none of the keys. It hands
email to a mail server, and passes sign-ons on to one provider. That was tested on the whole stack, as `docker compose up` starts it, with a mail server and a provider that
encrypt and ask for a login as real ones do:

- **Can the server's network reach either of them?** And where does the way out lead, for someone who got onto the server?
- **A device goes silent.** Does an email come, once, to everyone it should go to, and another when it's back?
- **The mail server is down** when there's something to say.
- **Someone follows the link in the email** in a browser that isn't signed in, and signs in at the provider.

It ran twice: with a provider made for the test, and with Keycloak, which many companies run themselves, set up as its own guide says.

## Results

| What | The test's own provider | Keycloak |
|---|---|---|
| The server's network reaches the mail server or the provider | No | No |
| The way out opens a connection to the provider | Yes | Yes |
| It opens one to anything else: the mail server's port, `example.com`, a cloud's metadata address, itself | No, refused | No, refused |
| From when the device counted as silent to its email | 60 s | 60 s |
| Emails for that device, to each of two people | 1 | 1 |
| The mail server was down: from when it was back to the email | 60 s | 60 s |
| From the sign-on button to the device's page | 0.7 s | 1.2 s |

The server looks once a minute, so up to a minute of the first figure is waiting for the next look. An email that couldn't go is tried again after a minute, then after longer.

With 100,000 devices, on a six-core desktop processor that other work shared:

| What the server does | How long it takes |
|---|---|
| Finds who is silent, every minute | 135 ms. 4.1 s the one time that all 100,000 fall silent together |
| Finds whose battery is low | 68 ms |
| Counts the last hour's crashes | 2 ms |
| Counts what's wrong now, on every page | 31 ms |
| Shows page 9,001 of what's wrong, ten to a page | 164 ms |
| Draws one chart of a dashboard | 2 to 187 ms |

## What it found

**Single sign-on had never worked outside a test.** The server asks the provider for its keys, and its network had no way out. The test until then ran the server's code beside a provider on one
machine, with no container and no network between them, and passed. Whatever has to reach something outside is tested in the whole stack now.

**A link in an email led to the login page,** also for someone who was signed in. The browser leaves out the session's cookie when a link comes from another site, on purpose. Tracegale
now answers such a request with a page that goes on by itself, and a login leads back to the page that was asked for. A real browser follows such links in every check of the web app.

**The last line of every email would have been missing,** which is its link. The test of what's in an email found that before anyone got one.

## The setup

- `server/test/way_out.py`, with Docker's own networks, on Linux with an AMD Ryzen 5 8500G (6 cores, 12 threads) that other work shared.
- The mail server takes email only over TLS and after a login. The provider signs its tokens with RS256 and checks the client's secret and PKCE.
- Tracegale 1.0.0-rc.35, on the day before its release.
- Keycloak 26.8.4, with a realm, a group, a person and a client, as an administrator would make them.
- The figures at 100,000 devices: `TestPagesAtScale` in `server/internal/store/scale_test.go`, against PostgreSQL 16, the median of five.

## What it doesn't show

- **Whether your provider or mail server is different.** Google, Microsoft and others speak the same standards, and weren't tried.
- **That an email arrives in an inbox** and not in the spam folder. That depends on the sender's domain.

## How to repeat it

```sh
server/test/way_out.py
server/test/way_out.py --keycloak
```

The first runs before every release. The raw results are in [`data/`](data/): [the test's own provider](data/2026-12-26-way-out.json),
[Keycloak](data/2026-12-26-way-out-keycloak.json), [100,000 devices](data/2026-12-26-alerts-at-scale.txt).
