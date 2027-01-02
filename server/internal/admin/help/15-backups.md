# Back up, and keep a copy elsewhere
<!-- order: 14 -->
<!-- icon: lucide/archive -->
<!-- summary: Choose how often, and send encrypted copies to Google, AWS, Backblaze or any other S3 storage. -->

Your server backs itself up every night. For real devices, also keep a copy somewhere else: a disk that fails takes the backups on it along.

![The Backups tab: how often, the copies, and what's there.](images/backups.png)

It's under **Administration**, **Server**, **Backups**, for server administrators.

> [!CAUTION]
> **Keep the backup key off the server.** Backups are encrypted to it, and without it nobody can restore one, not even you. Everything that leaves
> this server is encrypted, so the storage service can't read it either.

## How often

Click **Change**. A choice that the disk has no room for is refused.

| Your fleet | A sensible start |
|---|---|
| Trying it out | Every day |
| Devices at customers | Every 6 hours, with a copy elsewhere |
| A company that can't lose an hour | Every hour, with a copy elsewhere |

What happened since the last backup is what you'd lose. The server keeps all of the last two days, then one a day for as long as you choose, which is 30 days at first.

Losing less than an hour takes another kind of backup, which saves each change as it happens. Tracegale has none yet. If you need it, run the server on a machine whose disks
your provider copies all the time.

> [!TIP]
> **A very large fleet makes large backups:** about 10 GB for 100,000 devices that check in every hour. With a copy elsewhere, a week of them is enough on the server.

## Copy elsewhere
<!-- icon: lucide/cloud-upload -->

1. Make a bucket at one of these, and a key that can only write into it:

<!-- tabs -->

#### AWS

1. In **S3**, create a bucket. Leave **Block all public access** on, and turn on **Object Lock** if nobody should be able to delete the copies for a time.
2. In **IAM**, create a user without console access, and give it this policy with your bucket's name:

```json
{"Version": "2012-10-17", "Statement": [{"Effect": "Allow",
  "Action": ["s3:PutObject", "s3:AbortMultipartUpload"],
  "Resource": "arn:aws:s3:::your-bucket/*"}]}
```

3. Create an access key for that user. **Region** is the bucket's, such as `eu-central-1`.

#### Google

1. In **Cloud Storage**, create a bucket, with public access prevented.
2. In **IAM**, create a service account. On the bucket, under **Permissions**, give it the role **Storage Object Creator**.
3. In Cloud Storage's **Settings**, **Interoperability**, create an HMAC key for that service account. **Region** stays empty.

#### Backblaze

1. Under **Buckets**, create a private one. Turn on **Object Lock** if nobody should be able to delete the copies for a time.
2. Under **Application Keys**, add a key for that bucket alone, with **Write Only**. The master key doesn't work here.
3. **Region** is in the bucket's endpoint: `us-west-004` in `s3.us-west-004.backblazeb2.com`.

#### Another service

Most storage services speak S3, such as Cloudflare R2, Wasabi, DigitalOcean Spaces, Scaleway and Hetzner.

1. Create a private bucket, and a key that can only write into it, if the service has such keys.
2. Choose **Other (S3-compatible)**. **Address** is what the service calls its S3 endpoint, such as `https://s3.example.com`, without the bucket.
3. **Region** is the one the service names. If it names none, leave it empty.

If the service wants the bucket's name in front, type the address that way: `https://your-bucket.s3.example.com`.

<!-- /tabs -->

2. On the **Backups** tab, click **Set up**, fill in the bucket and the key, then **Test and save**.

   ![The form for the bucket and its key.](images/backup-copies.png)

3. Give the bucket a lifecycle rule that deletes files after 90 days, and unfinished uploads after 7. Tracegale never deletes there: its key can't.

> [!TIP]
> **It worked if:** the newest backup has a time under **Copied** a little later.

The newest backup is copied each time, with the server's settings, encrypted, beside it. If a copy fails, the server tries again, and says so in its
[**Inbox** and by email](14-alerts.md).

<details>
<summary>Why a key that can only write?</summary>

Whoever breaks into the server gets that key. With it they can neither read, change nor delete the copies you have. With a lock on the bucket, the same goes for
whoever breaks into your storage account.

</details>

<details>
<summary>What if someone takes over the server and copies our data to a storage of theirs?</summary>

Backups are encrypted to your backup key, which isn't on the server. The container that sends them reaches public addresses over HTTPS only, nothing in your own network,
and writes each new destination into its own log: `docker compose logs outside`. If your rules allow no way out at all, put `TRACEGALE_BACKUP_STORAGE=none` in `.env`
and run `docker compose up -d`. The web app can't change that.

Restore a copy from **before** the break-in. Whoever was in can't change the copies you have, if the key can only write, but could have sent false ones since.

</details>

<details>
<summary>Can the copies go to a storage in our own network, such as a NAS?</summary>

Yes, if it speaks S3. The server can't reach anything in your network until you allow it on the machine itself:

1. Put its address in `.env`, in the server's folder: `TRACEGALE_BACKUP_STORAGE=http://192.168.1.20:9000`.
2. Run `docker compose up -d`.
3. On the **Backups** tab choose **Other (S3-compatible)**, with the same address.

A service on the internet with another port than 443 needs the same line. With `https://`, its certificate must be one that computers trust by themselves.

</details>

<details>
<summary>Ours doesn't speak S3: Azure, Google Drive, Dropbox, OneDrive, SFTP</summary>

[rclone](https://rclone.org) is a free program that copies files to all of these, and many more. Install it on the server, and run `sudo rclone config` once to name your storage. Then
have it copy the backups every hour, with this line in `sudo crontab -e`:

```text
15 * * * * rclone copy /var/backups/tracegale mystorage:tracegale --include "*.tgbackup"
```

Change the folder if your backups are elsewhere. Two things are different from the built-in copies:

- **Tracegale can't tell when rclone fails.** Look now and then whether new files arrive.
- **The settings aren't copied.** The `.env` files beside the backups hold passwords as plain text, so the line above leaves them out. Keep a copy of `.env` in your password manager.

</details>

## Get one back
<!-- icon: lucide/archive-restore -->

1. Download the two files of the same time from the bucket into one folder: `tracegale-….tgbackup` and `tracegale-….env.age`.
2. On the new server, unpack the same release or a newer one. Don't start it.
3. In that folder, restore with your backup key. The server's settings come along:

```sh
./restore.sh /path/to/tracegale-20261230T030000Z.tgbackup /path/to/tracegale-backup.key
```

If it says that it left settings out, add those that are yours to `.env` by hand, and run `docker compose up -d`. From a storage it takes none that would
decide what runs on the new machine, or whose updates it trusts.

Copying stays paused after that, in case the old server still runs. Click **Go on** once it's gone.

> [!IMPORTANT]
> Try this once on a spare machine, before you need it. A backup that nobody ever restored is only a hope.

## Whose time is it?
<!-- icon: lucide/clock -->

| Where | Whose time |
|---|---|
| Everything in the web app | Yours, from your browser. Colleagues elsewhere see theirs |
| The hour of the backups | Of whoever chose it last. It moves with summer time |
| Emails from alerts | Of whoever saved the alert last |
| The API and the server's own log | UTC |

So the server's clock needs no time zone, only the right time.

Next: [When something goes wrong](12-troubleshooting.md).
