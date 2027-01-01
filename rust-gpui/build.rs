fn main() {
    println!("cargo:rerun-if-changed=assets/logo.ico");
    println!("cargo:rerun-if-changed=assets/icon.rc");
    embed_resource::compile(
        "assets/icon.rc",
        embed_resource::ParamsIncludeDirs(["assets"]),
    )
    .manifest_required()
    .expect("Cannot embed VHD Explorer icon");
}
