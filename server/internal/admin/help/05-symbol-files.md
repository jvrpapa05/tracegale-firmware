# Upload symbol files
<!-- order: 5 -->
<!-- icon: lucide/file-code -->
<!-- summary: Let Tracegale decode crashes by giving it each build's ELF file. -->

A crash holds only addresses. The ELF file of the exact build turns them into functions and source lines.

Upload this file for **every build you ship**:

| Build | File |
|---|---|
| With sysbuild | `build/<application>/zephyr/zephyr.elf` |
| Without sysbuild | `build/zephyr/zephyr.elf` |

## Upload in the web view

1. Open **Symbols**.
2. Choose the ELF file, then **Upload**.

![Symbol files: choose the ELF file and upload it. Every uploaded build is listed by build ID.](images/symbols.png)

> [!TIP]
> **It worked if:** the file is in the list. Crashes that were waiting for it are decoded straight away.

Uploading the same file twice does no harm.

## Or upload from your build machine

A CI pipeline that deploys with a deploy token can upload the ELF file in the same step: see [From CI](07-updates.md#from-ci). Under **Uploaded**, the list shows `CI` and the token's name for those, `Web` for the web app and `API` for an API token.

1. Choose your name at the foot of the sidebar, then **Your account**. Beside **API tokens**, choose **New token**.

![Your account page. New token is at the right of API tokens.](images/account-tokens.png)

2. Name it after the machine. Beside **Crashes**, choose **Read and write**, and leave the rest at **None**. Choose **Create token**.

![A token for one job: it can upload symbol files, and nothing else.](images/token-form.png)

3. Copy the token into your build system's secret store. It's shown only this once.

![A new token, shown once.](images/token-created.png)

4. After each build, upload the ELF file. **Symbols**, **From a script or CI** shows this command with your server's address, and how to get `server-ca.pem`:

```sh
curl --cacert server-ca.pem -H "Authorization: Bearer $TRACEGALE_TOKEN" \
  --data-binary @build/zephyr/zephyr.elf \
  "https://tracegale.example.com/api/v1/symbols?project=default&name=zephyr.elf"
```

`project` is the project's short name. Your account page lists yours, under **Your projects**. With only one project, you can leave it out.

> Behind a proxy with a public certificate, such as Pangolin? Leave out `--cacert server-ca.pem`.

> [!WARNING]
> Keep the token out of repositories, and revoke it on your account page when the machine is retired. It ends by itself on the day you chose, so make the next one in time.

## Delete old ones

Symbol files take space, often several megabytes each. **Devices** says how many run each build.

- **Delete … unused** removes those that no device runs, once they're over 30 days old. It's there when there are any.
- **Delete** next to a file removes that one, whatever runs it.

Crashes already decoded keep their backtraces. One of a deleted build that arrives later waits until the file is uploaded again.

Next: [Read crashes and issues](06-crashes.md).
