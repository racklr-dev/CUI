/* Shared pieces of the CUI AT-SPI adapter: the wire parser and the
 * conversion from CUI's semantic tree into an AccessKit TreeUpdate. */
use std::io::{Read, Write};

pub const MAGIC: u32 = 0x3149_5543; /* 'C','U','I','1' */
pub const SNAP: u8 = 1;
pub const ACT: u8 = 2;

#[derive(Clone, Debug)]
pub struct SemNode {
    pub id: u64,
    pub parent: u64,
    pub role: u32,
    pub state: u8,
    pub bounds: [f32; 4],
    pub name: String,
    pub value: String,
    pub test_id: String,
}

pub fn read_frame(r: &mut impl Read) -> std::io::Result<(u8, Vec<u8>)> {
    let mut header = [0u8; 9];
    r.read_exact(&mut header)?;
    let magic = u32::from_le_bytes(header[0..4].try_into().unwrap());
    if magic != MAGIC { return Err(std::io::Error::new(std::io::ErrorKind::InvalidData, "bad magic")); }
    let ty = header[4];
    let len = u32::from_le_bytes(header[5..9].try_into().unwrap()) as usize;
    let mut payload = vec![0u8; len];
    r.read_exact(&mut payload)?;
    Ok((ty, payload))
}

pub fn parse_snap(payload: &[u8]) -> Vec<SemNode> {
    let mut off = 0usize;
    let count = u32::from_le_bytes(payload[off..off + 4].try_into().unwrap()) as usize;
    off += 4;
    let mut nodes = Vec::with_capacity(count);
    for _ in 0..count {
        let id = u64::from_le_bytes(payload[off..off + 8].try_into().unwrap()); off += 8;
        let parent = u64::from_le_bytes(payload[off..off + 8].try_into().unwrap()); off += 8;
        let role = u32::from_le_bytes(payload[off..off + 4].try_into().unwrap()); off += 4;
        let state = payload[off]; off += 1;
        let mut bounds = [0f32; 4];
        for b in bounds.iter_mut() {
            *b = f32::from_le_bytes(payload[off..off + 4].try_into().unwrap()); off += 4;
        }
        let nl = u16::from_le_bytes(payload[off..off + 2].try_into().unwrap()) as usize; off += 2;
        let name = String::from_utf8_lossy(&payload[off..off + nl]).into_owned(); off += nl;
        let vl = u16::from_le_bytes(payload[off..off + 2].try_into().unwrap()) as usize; off += 2;
        let value = String::from_utf8_lossy(&payload[off..off + vl]).into_owned(); off += vl;
        let tl = u16::from_le_bytes(payload[off..off + 2].try_into().unwrap()) as usize; off += 2;
        let test_id = String::from_utf8_lossy(&payload[off..off + tl]).into_owned(); off += tl;
        nodes.push(SemNode { id, parent, role, state, bounds, name, value, test_id });
    }
    nodes
}

pub fn role_of(r: u32) -> accesskit::Role {
    match r {
        1 => accesskit::Role::Group,
        2 => accesskit::Role::Label,
        3 => accesskit::Role::Button,
        4 => accesskit::Role::TextInput,
        5 => accesskit::Role::CheckBox,
        6 => accesskit::Role::Switch,
        7 => accesskit::Role::Slider,
        8 => accesskit::Role::Tab,
        9 => accesskit::Role::TabPanel,
        10 => accesskit::Role::ComboBox,
        11 => accesskit::Role::ListItem,
        12 => accesskit::Role::Dialog,
        13 => accesskit::Role::MenuItem,
        14 => accesskit::Role::Splitter,
        15 => accesskit::Role::Link,
        16 => accesskit::Role::Table,
        17 => accesskit::Role::Row,
        18 => accesskit::Role::Cell,
        _ => accesskit::Role::GenericContainer,
    }
}

pub fn apply_state(node: &mut accesskit::Node, s: u8) {
    if s & 1 != 0 { node.set_toggled(accesskit::Toggled::True); }
    if s & 2 != 0 { node.set_selected(true); }
    if s & 4 != 0 { node.set_expanded(true); }
    if s & 8 != 0 { node.set_disabled(); }
}

/* Builds a full TreeUpdate from a snapshot. The node whose parent is 0 is the
 * root; when there is none, node 0 becomes a synthetic root. */
pub fn build_update(nodes: &[SemNode]) -> accesskit::TreeUpdate {
    let mut pairs: Vec<(accesskit::NodeId, accesskit::Node)> = Vec::with_capacity(nodes.len());
    let mut id_of: std::collections::HashMap<u64, accesskit::NodeId> = std::collections::HashMap::new();
    for n in nodes {
        let mut node = accesskit::Node::new(role_of(n.role));
        if !n.name.is_empty() { node.set_label(n.name.clone()); }
        if !n.value.is_empty() { node.set_value(n.value.clone()); }
        let b = accesskit::Rect::new(n.bounds[0] as f64, n.bounds[1] as f64,
            (n.bounds[0] + n.bounds[2]) as f64, (n.bounds[1] + n.bounds[3]) as f64);
        node.set_bounds(b);
        apply_state(&mut node, n.state);
        if n.role == 3 || n.role == 15 { node.add_action(accesskit::Action::Click); }
        let id = accesskit::NodeId(n.id);
        id_of.insert(n.id, id);
        pairs.push((id, node));
    }
    /* Wire children: parent id -> child ids. A node whose parent is 0 or is
     * absent from this snapshot is top-level and hangs off the synthetic root,
     * so every node stays reachable from the tree root (no orphans). */
    let mut children: std::collections::HashMap<u64, Vec<accesskit::NodeId>> = std::collections::HashMap::new();
    let mut top: Vec<accesskit::NodeId> = Vec::new();
    for n in nodes {
        if n.parent != 0 && id_of.contains_key(&n.parent) {
            children.entry(n.parent).or_default().push(accesskit::NodeId(n.id));
        } else {
            top.push(accesskit::NodeId(n.id));
        }
    }
    /* Synthetic root: CUI sends a flat list of top-level nodes (parent == 0)
     * rather than one rooted tree, so we own them under a fixed root node. */
    let mut root_node = accesskit::Node::new(accesskit::Role::Window);
    root_node.set_children(top);
    pairs.push((accesskit::NodeId(0), root_node));
    for (id, node) in pairs.iter_mut() {
        if let Some(kids) = children.get(&id.0) { node.set_children(kids.clone()); }
    }
    let root = accesskit::NodeId(0);
    accesskit::TreeUpdate {
        nodes: pairs,
        tree: Some(accesskit::Tree::new(root)),
        focus: root,
    }
}

pub fn encode_act(id: u64, action: u32, value: f64, text: &str) -> Vec<u8> {
    let t = text.as_bytes();
    let mut payload = Vec::with_capacity(8 + 4 + 8 + 2 + t.len());
    payload.extend_from_slice(&id.to_le_bytes());
    payload.extend_from_slice(&action.to_le_bytes());
    payload.extend_from_slice(&value.to_le_bytes());
    payload.extend_from_slice(&(t.len() as u16).to_le_bytes());
    payload.extend_from_slice(t);
    let mut frame = Vec::with_capacity(9 + payload.len());
    frame.extend_from_slice(&MAGIC.to_le_bytes());
    frame.push(ACT);
    frame.extend_from_slice(&(payload.len() as u32).to_le_bytes());
    frame.extend_from_slice(&payload);
    frame
}

pub fn write_act(w: &mut impl Write, id: u64, action: u32, value: f64, text: &str) {
    let _ = w.write_all(&encode_act(id, action, value, text));
}
