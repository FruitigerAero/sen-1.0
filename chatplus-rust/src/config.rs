use serde_json::Value;
use std::collections::HashMap;
use std::fs;

#[derive(Debug, Default)]
pub struct ApiConfig {
    pub values: HashMap<String, String>,
    pub routes: HashMap<String, String>,
}

impl ApiConfig {
    /// Load defaults plus an optional user override from external files.
    pub fn load(default_path: &str, override_path: Option<&str>) -> Result<Self, String> {
        let mut cfg = ApiConfig::default();
        cfg.merge_file(default_path)?;
        if let Some(path) = override_path {
            if !path.is_empty() {
                let _ = cfg.merge_file(path);
            }
        }
        Ok(cfg)
    }

    /// Build config from JSON strings (used by the Qt FFI bridge).
    pub fn from_json(default_json: &str, override_json: Option<&str>) -> Result<Self, String> {
        let mut cfg = ApiConfig::default();
        cfg.merge_json(default_json)?;
        if let Some(text) = override_json {
            if !text.is_empty() {
                let _ = cfg.merge_json(text);
            }
        }
        Ok(cfg)
    }

    fn merge_json(&mut self, text: &str) -> Result<(), String> {
        let root: Value = serde_json::from_str(text).map_err(|e| e.to_string())?;
        self.apply_root(&root);
        Ok(())
    }

    fn merge_file(&mut self, path: &str) -> Result<(), String> {
        let bytes = fs::read(path).map_err(|e| format!("{path}: {e}"))?;
        let root: Value = serde_json::from_slice(&bytes).map_err(|e| format!("{path}: {e}"))?;
        self.apply_root(&root);
        Ok(())
    }

    fn apply_root(&mut self, root: &Value) {
        if let Some(values) = root.get("values").and_then(Value::as_object) {
            for (key, value) in values {
                if let Some(text) = value.as_str() {
                    self.values.insert(key.clone(), text.to_owned());
                }
            }
        }
        if let Some(routes) = root.get("routes").and_then(Value::as_object) {
            for (key, value) in routes {
                if let Some(text) = value.as_str() {
                    self.routes.insert(key.clone(), text.to_owned());
                }
            }
        }
    }

    pub fn route(&self, key: &str) -> String {
        self.routes
            .get(key)
            .cloned()
            .unwrap_or_else(|| format!("/api/{}", key.replace('.', "/")))
    }

    pub fn value(&self, key: &str) -> String {
        self.values.get(key).cloned().unwrap_or_default()
    }
}
