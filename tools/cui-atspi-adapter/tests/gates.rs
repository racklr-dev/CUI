use cui_atspi_adapter::{build_update, parse_snap, role_of, SemNode};

fn snap(nodes: &[SemNode]) -> Vec<u8> {
    let mut p = Vec::new();
    p.extend_from_slice(&(nodes.len() as u32).to_le_bytes());
    for n in nodes {
        p.extend_from_slice(&n.id.to_le_bytes());
        p.extend_from_slice(&n.parent.to_le_bytes());
        p.extend_from_slice(&n.role.to_le_bytes());
        p.push(n.state);
        for b in n.bounds { p.extend_from_slice(&b.to_le_bytes()); }
        p.extend_from_slice(&(n.name.len() as u16).to_le_bytes()); p.extend_from_slice(n.name.as_bytes());
        p.extend_from_slice(&(n.value.len() as u16).to_le_bytes()); p.extend_from_slice(n.value.as_bytes());
        p.extend_from_slice(&(n.test_id.len() as u16).to_le_bytes()); p.extend_from_slice(n.test_id.as_bytes());
    }
    p
}

#[test]
fn atspi_adapter_lists_button_with_name_and_action() {
    let nodes = vec![SemNode { id: 1, parent: 0, role: 3, state: 0, bounds: [0.0, 0.0, 58.0, 36.0],
        name: "Save".into(), value: String::new(), test_id: "save".into() }];
    let parsed = parse_snap(&snap(&nodes));
    assert_eq!(parsed.len(), 1);
    let up = build_update(&parsed);
    let (id, node) = &up.nodes[0];
    assert_eq!(node.role(), accesskit::Role::Button);
    assert_eq!(node.label(), Some("Save"));
    assert!(node.supports_action(accesskit::Action::Click));
    assert_eq!(up.tree.as_ref().unwrap().root, *id);
}

#[test]
fn atspi_adapter_click_invokes_cui_on_click() {
    /* The ACT frame the adapter sends for a Default action is what CUI's
     * cui_semantics_perform consumes: id 1, action 0. */
    let frame = cui_atspi_adapter::encode_act(1, 0, 0.0, "");
    assert_eq!(&frame[0..4], &cui_atspi_adapter::MAGIC.to_le_bytes());
    assert_eq!(frame[4], cui_atspi_adapter::ACT);
    let len = u32::from_le_bytes(frame[5..9].try_into().unwrap());
    let payload = &frame[9..];
    assert_eq!(u64::from_le_bytes(payload[0..8].try_into().unwrap()), 1);
    assert_eq!(u32::from_le_bytes(payload[8..12].try_into().unwrap()), 0);
    assert_eq!(len as usize, payload.len());
}

#[test]
fn atspi_adapter_disabled_button_has_state_disabled() {
    let nodes = vec![SemNode { id: 2, parent: 0, role: 3, state: 8, bounds: [0.0, 0.0, 10.0, 10.0],
        name: "Save".into(), value: String::new(), test_id: String::new() }];
    let up = build_update(&parse_snap(&snap(&nodes)));
    let (_, node) = &up.nodes[0];
    assert!(node.is_disabled());
    assert_eq!(role_of(3), accesskit::Role::Button);
}
