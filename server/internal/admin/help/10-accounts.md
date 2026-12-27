# Manage members and projects
<!-- order: 12 -->
<!-- icon: lucide/users -->
<!-- summary: Add people, choose what each can do, organize devices into projects, and see who did what. -->

Give everyone their own account, so that nobody shares a password, and the audit log shows who did what.

| | What it holds |
|---|---|
| **Organization** | Members, each with a role, and projects |
| **Project** | Devices, and everything about them. Nothing in one can be seen from another. Use one for each product |

The top of the sidebar names the organization and project you're in. With more than one, choose another from the list, and the
whole view switches to it. Scripts name a project by its short name, which your account page lists.

## Roles

| Role | Can |
|---|---|
| **Viewer** | Read everything about the fleet, but not download coredumps |
| **Operator** | Also add and revoke devices, set cohorts, upload symbol files and releases, run rollouts, and download coredumps |
| **Administrator** | Also manage members, projects and signing keys, delete revoked devices and enrollment keys, and read the audit log |
| **Server administrator** | Work in every project, add organizations, make service tokens, and disable accounts. It's for the whole install, not one organization |

> [!TIP]
> Give each person the least they need, and each API token too: you choose what it may read and change, in which projects, and for how long. It never does more than its account can.

## Add someone

1. Open **Members**, then **Add an account**.

![Members. Add an account is at the top right.](images/users-add.png)

2. Enter a username, choose a role, and choose **Create account**.
3. Give them the temporary password in person or through a password manager. It's shown only this once.

![A new account and its temporary password.](images/user-created.png)

They choose their own password when they first log in.

![The first login with a temporary password.](images/first-login.png)

<details>
<summary>What about single sign-on?</summary>

If it's set up, the login page has a **Log in with** button. Your account is made the first time you use it. Your groups at the sign-on service decide your role each time, and your password is managed there.

</details>

## Change or remove someone

| To | Do this |
|---|---|
| Change a role | On **Members**, choose the new role in their row. You can't change your own |
| Take someone out of this organization | On **Members**, open the menu at the end of their row, and choose **Remove** |
| Stop an account everywhere | A server administrator chooses **Disable everywhere…** in the same menu. They're logged out, their API tokens stop, and their history stays |

![Disabling an account asks you to confirm first.](images/user-disable.png)

## Add a project

1. On **Members**, under **Projects**, open **New project**. Enter a name and a short name, such as `pumps`. Scripts use the short name, and it never changes.
2. Switch to it at the top of the sidebar, and add its devices.

To rename or delete a project, choose its name in the same list. One that still has devices can't be deleted.

Server administrators add, rename and delete organizations under **Organizations**.

## Limit what an organization may have

As a server administrator, open **Organizations**, choose **Edit** beside it, and fill in its **Limits**. Left empty, there's none.

| Limit | What counts |
|---|---|
| **Devices** | All but the revoked ones |
| **Members** | Accounts with a role in it |
| **Projects** | Every one |
| **Storage, MB** | Firmware images and symbol files together |

What's there already stays and goes on working. More is refused, with the reason. A device that enrolls when there's no room asks again every hour, and gets in once there is.

## Manage customers from another service

Your own customer portal can add organizations, projects and members by itself, with a **service token**:

1. As a server administrator, open **Organizations**, then **Service tokens**.
2. Name the token after the service, choose how long it lasts, and choose **Create token**.
3. Copy it into the service's secret store. It's shown only this once.

It can't reach any device, update, crash or log. But it can make an account that can, so guard it like a password. The
[API reference](https://jvrpapa05.github.io/tracegale-firmware/reference/api/sign-up-a-customer/) has the calls.

## See who did what

**Audit log** lists every change, newest first, with the account, the time and the address it came from. An event's time opens its details. Events are kept for 400 days.

![The audit log.](images/audit.png)

## Passwords

| To | Do this |
|---|---|
| Change yours | Choose your name at the foot of the sidebar, **Your account**, **Change password**. Your other browsers are logged out |
| Stop someone who used your account | Change your password, then choose **Log out the others** on your account's page |
| Replace a forgotten one | On the server, run the command below. It gives a new temporary password |

```sh
docker compose exec server /tracegale reset-password <username>
```

Next: [Reach Tracegale from outside](11-remote-access.md).
