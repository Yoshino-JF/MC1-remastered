// Only enabled in the opt-in 64-bit Fastmem experiment.
extern "C" {
    fn sand_reserve(size:usize)->*mut u8;
    fn sand_release(ptr:*mut u8);
}
enum Arena { Mapped(*mut u8), Ordinary(Vec<u8>) }
impl Arena {
    fn new()->Self {
        let ptr=unsafe{sand_reserve(GUEST_SIZE)};
        if ptr.is_null() {Self::Ordinary(vec![0;GUEST_SIZE])} else {Self::Mapped(ptr)}
    }
}
impl std::ops::Deref for Arena {
    type Target=[u8];
    fn deref(&self)->&[u8] {
        match self {Self::Ordinary(v)=>v, Self::Mapped(p)=>unsafe{std::slice::from_raw_parts(*p,GUEST_SIZE)}}
    }
}
impl std::ops::DerefMut for Arena {
    fn deref_mut(&mut self)->&mut [u8] {
        match self {Self::Ordinary(v)=>v, Self::Mapped(p)=>unsafe{std::slice::from_raw_parts_mut(*p,GUEST_SIZE)}}
    }
}
impl Drop for Arena {
    fn drop(&mut self) {
        if let Self::Mapped(ptr)=self {unsafe{sand_release(*ptr)}}
    }
}
