fn main() {
    println!("cargo:rustc-link-lib=canberra");
    println!("cargo:rerun-if-changed=../protocol/ext-data-control-v1.xml");
    println!("cargo:rerun-if-changed=../assets/snap.wav");
}
