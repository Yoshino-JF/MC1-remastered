fn main() -> Result<(),String> {
    use std::io::Read;
    let mut lib=Vec::new();
    std::io::stdin().take(6965993).read_to_end(&mut lib).map_err(|e|e.to_string())?;
    if lib.len()!=6965992 {return Err("expected the HD 3.4.2 ARM library".into())}
    // Stop at relocation. No attach, constructors, JNI or entry points.
    for line in bundle::Linked::link(&[&lib])?.report() { println!("{line}"); }
    Ok(())
}
