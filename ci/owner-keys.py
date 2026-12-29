#!/usr/bin/env python3
"""Run on the owner's trusted workstation. No keys enter git or process arguments."""
import secrets, tempfile, base64, getpass, hashlib, json, os, pathlib, subprocess, sys

repo = "iamloghin/movietime"
environment = "movietime-signing"
os.umask(0o077)
os.environ.pop("GH_DEBUG",None)
os.environ.pop("DEBUG",None)
def run(*args,data=None,env=None):
    return subprocess.run(args,input=data,stdout=subprocess.PIPE,check=True,env=env).stdout

if sys.argv[1:]==["bootstrap"]:
    if os.getenv("GITHUB_REPOSITORY")!=repo or os.getenv("GITHUB_REF")!="refs/heads/main" or os.getenv("GITHUB_RUN_ATTEMPT")!="1" or not os.getenv("GH_TOKEN"):
        sys.exit("Require first authorized run on main")
    temp=tempfile.TemporaryDirectory(dir=os.environ["RUNNER_TEMP"])
    sys.argv=["owner-keys.py","bootstrap",temp.name]
if len(sys.argv)!=3 or sys.argv[1] not in ("create","upload","bootstrap"):
    sys.exit("Usage: owner-keys.py create|upload /absolute/private/backup-directory")
mode=sys.argv[1]
folder=pathlib.Path(sys.argv[2]).expanduser().resolve()
if not pathlib.Path(sys.argv[2]).expanduser().is_absolute():
    sys.exit("Use an absolute directory outside git")
if mode=="create":
    folder.mkdir(mode=0o700,exist_ok=False)
if not folder.is_dir() or folder.stat().st_mode & 0o077:
    sys.exit("Require an owner-only directory (0700)")
if any((p/".git").exists() for p in [folder,*folder.parents]):
    sys.exit("Refusing to store credentials under a checkout")
if mode!="create":
    api="repos/"+repo+"/environments/"+environment
    config=json.loads(run("gh","api",api))
    policy=config.get("deployment_branch_policy") or {}
    if not any(rule["type"]=="required_reviewers" for rule in config["protection_rules"]):
        sys.exit("Set required reviewers for the protected environment first")
    if not policy.get("custom_branch_policies"):
        sys.exit("Restrict the environment to the main branch only")
    rules=json.loads(run("gh","api",api+"/deployment-branch-policies"))
    if rules["total_count"]!=1 or rules["branch_policies"][0]["name"]!="main" or rules["branch_policies"][0].get("type")!="branch":
        sys.exit("Only the exact main branch can sign")
    existing={s["name"] for s in json.loads(run("gh","secret","list","--repo",repo,"--env",environment,"--json","name"))}
    pins={v["name"]:v["value"] for v in json.loads(run("gh","variable","list","--repo",repo,"--env",environment,"--json","name,value")) if v["name"].startswith("MT_")}

    if "MT_P12_PASSWORD" in existing and not all("MT_"+r+"_SHA256" in pins for r in ("PHONE","TV","AUTHOR","DISTRIBUTOR")):
        sys.exit("Existing password without complete pins. Review environment manually.")

    if mode=="bootstrap" and (any(n.startswith("MT_") for n in existing) or pins):
        sys.exit("Existing signing state. Refusing bootstrap or rotation.")
roles=["phone","tv","author","distributor"]
def keytool(role,*args):
    return run("keytool",*args,"-alias",role,"-storetype","PKCS12","-keystore",str(folder/(role+".p12")),
               "-storepass:env","LOCAL_PASS",env={"PATH":os.environ["PATH"],"LOCAL_PASS":password,"HOME":str(folder)})
password=secrets.token_hex(32) if mode=="bootstrap" else getpass.getpass("Password for the four encrypted P12 backups (password manager, 24+ ASCII characters): ")
if not password.isascii() or not password.isalnum() or len(password)<24:
    sys.exit("Use at least 24 random alphanumeric ASCII characters")
if mode=="create" and password!=getpass.getpass("Confirm password: "): sys.exit("Mismatch")
for role in roles:
    if mode!="upload":
        keytool(role,"-genkeypair","-keyalg","RSA","-keysize","3072","-validity","10000",
                "-dname","CN=MovieTime "+role+",O=MovieTime")
    cert=keytool(role,"-exportcert")
    digest=hashlib.sha256(cert).hexdigest()
    print(role,"public certificate SHA256",digest)
    if mode!="create":
        name="MT_"+role.upper()
        pin=name+"_SHA256"
        secret=name+"_P12_B64"
        if pin in pins and pins[pin]!=digest: sys.exit("Certificate pin mismatch, no rotation allowed")
        if secret in existing and pin not in pins: sys.exit("Unrecognized existing signing secret")
        if pin not in pins:
            run("gh","variable","set",pin,"--repo",repo,"--env",environment,"--body",digest)
        if secret not in existing:
            run("gh","secret","set",secret,"--repo",repo,"--env",environment,
                data=base64.b64encode((folder/(role+".p12")).read_bytes()))
if mode!="create" and "MT_P12_PASSWORD" not in existing:
    run("gh","secret","set","MT_P12_PASSWORD","--repo",repo,"--env",environment,data=password.encode())
