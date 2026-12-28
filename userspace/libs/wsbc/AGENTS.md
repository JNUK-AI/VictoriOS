# Runtime maintenance

Follow the repository engineering guide. Update the [local model](models/sysml/WsbcModel.sysml) before changing behaviour.
Build the `wsbc_tests` and `wsbc-run` targets. Run the exact `wsbc_tests` entry and the local admission proof.
Keep the version 1 fixtures independent of the candidate reader. Compare with the pinned Warspite corpus before changing the host interface.
