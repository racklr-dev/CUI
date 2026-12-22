/* cui-atspi-adapter: connects to a CUI app's accessibility socket, reads
 * SNAP frames, and mirrors the tree to AT-SPI through AccessKit. ACT frames
 * go back to the app. The app never touches D-Bus (freyr pattern). */
use std::io::Read;
use std::os::unix::net::UnixStream;
use std::sync::{Arc, Mutex};

use cui_atspi_adapter::{build_update, parse_snap, read_frame, write_act, SemNode, ACT};

struct Shared {
    nodes: Vec<SemNode>,
    out: UnixStream,
}

struct Activation(Arc<Mutex<Shared>>);
impl accesskit::ActivationHandler for Activation {
    fn request_initial_tree(&mut self) -> Option<accesskit::TreeUpdate> {
        let g = self.0.lock().unwrap();
        /* Empty snapshot: stay Pending until a real tree arrives, so
         * accesskit_consumer never sees a root id missing from the nodes. */
        if g.nodes.is_empty() { None } else { Some(build_update(&g.nodes)) }
    }
}

struct Action(Arc<Mutex<Shared>>);
impl accesskit::ActionHandler for Action {
    fn do_action(&mut self, req: accesskit::ActionRequest) {
        let mut g = self.0.lock().unwrap();
        let (action, value) = match req.action {
            accesskit::Action::Click => (2u32, 0f64),      /* CUI_SEMANTIC_ACTIVATE */
            accesskit::Action::Increment => (4, 1.0),     /* CUI_SEMANTIC_INCREMENT */
            accesskit::Action::Decrement => (8, -1.0),    /* CUI_SEMANTIC_DECREMENT */
            _ => return,
        };
        write_act(&mut g.out, req.target.0, action, value, "");
    }
}

struct Deactivation;
impl accesskit::DeactivationHandler for Deactivation {
    fn deactivate_accessibility(&mut self) {}
}

fn main() {
    let path = std::env::args().nth(1)
        .or_else(|| std::env::var("CUI_ACCESSIBILITY_SOCKET").ok())
        .unwrap_or_else(|| "/tmp/cui-a11y.sock".into());
    let sock = UnixStream::connect(&path)
        .unwrap_or_else(|e| { eprintln!("cui-atspi-adapter: connect {path}: {e}"); std::process::exit(1); });
    let shared = Arc::new(Mutex::new(Shared { nodes: Vec::new(), out: sock.try_clone().expect("clone") }));
    let mut adapter = accesskit_unix::Adapter::new(
        Activation(Arc::clone(&shared)),
        Action(Arc::clone(&shared)),
        Deactivation,
    );
    let mut reader = sock;
    loop {
        let (ty, payload) = match read_frame(&mut reader) {
            Ok(v) => v,
            Err(_) => break,
        };
        if ty == ACT { continue; }
        let nodes = parse_snap(&payload);
        shared.lock().unwrap().nodes = nodes;
        adapter.update_if_active(|| build_update(&shared.lock().unwrap().nodes));
    }
}
