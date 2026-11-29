"""Create (or update) the free Hugging Face Space and upload the server + model.

Sign in once first:  ..\\train\\.venv\\Scripts\\huggingface-cli login
Then:                ..\\train\\.venv\\Scripts\\python deploy_space.py
"""
import sys
from pathlib import Path

from huggingface_hub import HfApi

HERE = Path(__file__).parent
MODEL = HERE.parent / "train" / "model.gguf"
NAME = sys.argv[1] if len(sys.argv) > 1 else "toche-assistant"

api = HfApi()
user = api.whoami()["name"]
repo = f"{user}/{NAME}"
print("Space:", repo)

api.create_repo(repo, repo_type="space", space_sdk="docker", space_hardware="cpu-basic",
                private=False, exist_ok=True)
api.upload_folder(repo_id=repo, repo_type="space", folder_path=HERE,
                  allow_patterns=["app.py", "Dockerfile", "mock_model.py", "README.md",
                                  "requirements.txt", "test_app.py"],
                  commit_message="Server files")
if not MODEL.exists():
    sys.exit(f"Model not found: {MODEL} - run train/run_all.ps1 first.")
print(f"Uploading {MODEL.name} ({MODEL.stat().st_size / 1e6:.0f} MB)...")
api.upload_file(path_or_fileobj=MODEL, path_in_repo="model.gguf", repo_id=repo,
                repo_type="space", commit_message="Model")
print(f"\nDone. Building now (5-10 min): https://huggingface.co/spaces/{repo}")
print(f"Paste into Settings -> Assistant: https://{user.lower()}-{NAME}.hf.space")
