# SDK license pipeline

The SDK manager accepts the licenses successfully. The workflow temporarily disables Bash `pipefail` only for the `yes | sdkmanager --licenses` pipeline because `yes` is expected to receive SIGPIPE after all licenses are accepted. The SDK manager's own exit status still controls success.
