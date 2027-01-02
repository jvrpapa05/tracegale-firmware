# Get an email when something's wrong
<!-- order: 10 -->
<!-- icon: lucide/bell -->
<!-- summary: Hear when a device goes silent, crashes, fails an update or passes a limit. -->

An alert looks at your fleet once a minute, and sends an email when it finds something.

![What's wrong now, and the alerts that found it.](images/alerts.png)

## Set one up

1. Open **Alerts**, then **New alert**, and choose what it's about.

   ![What an alert can be about, beside the page.](images/alert-pick.png)

2. Say when it counts, and who gets the email.

   ![The form for a battery that gets weak.](images/alert-form.png)

| Tell me when | It counts |
|---|---|
| **A device goes silent** | It hasn't checked in for as long as you say. Choose at least twice your check-in interval |
| **A metric passes a limit** | A device's last value is below or above it, for as long as you say |
| **Devices crash** | A new kind of crash, one that's back after you archived it, or more crashes in an hour than you say |
| **An update fails** | On a device, or on so many that the rollout paused itself |

Each is about the whole fleet or one cohort.

> [!TIP]
> **It worked if:** the alert is in the list. A device that's silent already is under **Wrong now** within a minute.

## What the emails say

```text
Subject: Field meters: 2 devices are silent

- Meter 0117, since 2:05 PM
  https://fleet.example.com/p/2/devices/dev-…
- Meter 0342, since 2:11 PM
  https://fleet.example.com/p/2/devices/dev-…
```

You get another one when it's over. Things that go wrong together are in one email.

<details>
<summary>How many emails can that be?</summary>

At most one every 10 minutes from each alert, and after five in a day, one an hour. Everything that happened meanwhile is in the next.

</details>

<details>
<summary>What if my server was off for a night?</summary>

It couldn't hear anyone then, so nobody counts as silent for that time.

</details>

<details>
<summary>What if the mail server is down?</summary>

Emails wait, and are tried again for three days. **Alerts** says so meanwhile.

</details>

## Let the server send email
<!-- icon: lucide/mail -->

A server administrator does this once.

1. Open **Administration**, **Server**, then **Set up email**. Fill in your mail provider's SMTP server, and the username and password of the mailbox that sends.
   The port follows the encryption: 465 for TLS, 587 for STARTTLS.

   ![The form for the SMTP server: its name, port, encryption, login and the sender.](images/email-set-up.png)

2. Click **Save**, then **Send a test**. If it doesn't arrive, the page says what the SMTP server answered.
3. At **Email server problems to**, say who hears when its disk fills up, a backup is missing, or it's short of memory.

   | Choice | What it does |
   |---|---|
   | **Disk limit** | 80% full at first. A second email comes when it's nearly full |
   | **Also when a new version is out** | One email for each new version. Nothing installs itself |

   ![Email on the Server page, once it's set up.](images/server-email.png)

The password is stored encrypted, and no page shows it again.

> [!IMPORTANT]
> A server that's off can't say so. Have something outside look at `https://<your server>:8444/healthz`, such as Uptime Kuma.

<details>
<summary>Who can set up alerts?</summary>

Operators and administrators. Everyone in the project sees them. The audit log has who changed one, and where its emails go.

</details>

Next: [Read your devices' logs](09-logs.md).
