const IDS_TOF = ['ai', 'ac', 'ad', 'bi', 'bc', 'bd'];
const IDS_TCRT = ['fl', 'fr', 'bl', 'br'];
const NOMBRES_ESTADO = [
	'ATAQUE AI+AC+AD', 'ATAQUE AI+AC', 'ATAQUE AI+AD', 'ATAQUE AC+AD',
	'ATAQUE AI', 'ATAQUE AC', 'ATAQUE AD',
	'ATAQUE BI+BC+BD', 'ATAQUE BI+BC', 'ATAQUE BI+BD', 'ATAQUE BC+BD',
	'ATAQUE BI', 'ATAQUE BC', 'ATAQUE BD',
	'MEMORIA AI CORTA', 'MEMORIA AD CORTA', 'MEMORIA BI CORTA', 'MEMORIA BD CORTA',
	'MEMORIA AI SUAVE', 'MEMORIA AD SUAVE', 'MEMORIA BI SUAVE', 'MEMORIA BD SUAVE',
	'MEMORIA FRENTE', 'MEMORIA ATRAS',
	'MEMORIA AI LARGA', 'MEMORIA AD LARGA', 'MEMORIA BI LARGA', 'MEMORIA BD LARGA',
	'ESTRELLA', 'BUSQUEDA'
];

const telemetryState = {
	conectado: false,
	ultimoPaquete: 0,
	tof: { ai: null, ac: null, ad: null, bi: null, bc: null, bd: null },
	tcrt: { fl: null, fr: null, bl: null, br: null },
	motors: { left: null, right: null, stallL: null, stallR: null },
	fsm: { state: null, strategy: null, cycleTime: null, started: false, estop: false },
	storage: { used: null, total: null, matches: null, matchesList: [] },
	sync: { state: 'IDLE', match: '', chunksSent: null, chunksTotal: null, bytesSent: null, bytesTotal: null, message: '' },
	mqttConnected: false,
	battery: { raw: null, mv: null },
	evasion: false,
	inicio: false,
	wifi: null,
	heap: null,
	tiempo: null,
	drv: { d1: null, d2: null, d3: null, d4: null },
	tofDiag: {
		ai: { est: null, sig: null, amb: null },
		ac: { est: null, sig: null, amb: null },
		ad: { est: null, sig: null, amb: null },
		bi: { est: null, sig: null, amb: null },
		bc: { est: null, sig: null, amb: null },
		bd: { est: null, sig: null, amb: null }
	}
};

const profilesState = { capacity: 8, names: [] };

const dato = (valor, sufijo = '') => Number.isFinite(valor) ? `${valor}${sufijo}` : '--';
const distanciaValida = valor => Number.isFinite(valor) && valor > 0 && valor < 8190;

let requestSeq = 0;
const solicitudes = new Map();

function mostrarToast(texto, tipo = 'safe') {
	const toast = document.getElementById('toast');
	if (!toast) return;
	const fondo = tipo === 'danger' ? 'var(--danger)'
		: tipo === 'warning' ? 'var(--warning)'
		: tipo === 'accent' ? 'var(--accent)'
		: 'var(--safe)';
	toast.textContent = texto;
	toast.style.backgroundColor = fondo;
	toast.style.color = tipo === 'warning' ? '#000' : '#fff';
	toast.classList.remove('hidden');
	clearTimeout(mostrarToast._timer);
	mostrarToast._timer = setTimeout(() => toast.classList.add('hidden'), 5000);
}

function nuevoRequestId() {
	return String(++requestSeq);
}

function enviarOrden(tipo, payload) {
	if (!ws || ws.readyState !== WebSocket.OPEN) {
		mostrarToast('Sin conexión con el robot.', 'warning');
		return null;
	}
	const request_id = nuevoRequestId();
	solicitudes.set(request_id, { tipo, ts: Date.now() });
	const mensaje = { type: tipo, request_id };
	if (payload !== undefined) mensaje.payload = payload;
	ws.send(JSON.stringify(mensaje));
	return request_id;
}

function valorNum(id) {
	const el = document.getElementById(id);
	return el ? Number(el.value) : 0;
}

function construirPayload() {
	return {
		motores: {
			normal: { izq: valorNum('normal_i'), der: valorNum('normal_d') },
			ataque: { izq: valorNum('ataque_i'), der: valorNum('ataque_d') },
			pronunciado: { izq: valorNum('pronunciado_i'), der: valorNum('pronunciado_d') },
			maximo: { izq: valorNum('max_i'), der: valorNum('max_d') },
			giro: { izq: valorNum('giro_i'), der: valorNum('giro_d') }
		},
		tiempos: {
			tof_corto_plazo: valorNum('memoria_CT'),
			tof_largo_plazo: valorNum('memoria_LT'),
			retroceso: valorNum('retroceso'),
			recta_star: valorNum('recta_estrella'),
			giro_star: valorNum('giro_estrella')
		},
		sensores: {
			dist_max_mm: valorNum('distancia_maxima'),
			umbral_color: valorNum('umbral_color')
		},
		sistema: {
			modo: valorNum('modo'),
			monitor: valorNum('monitor'),
			estrategia: valorNum('estrategia')
		}
	};
}

function setFormValue(id, valor) {
	if (valor === null || valor === undefined || valor === '') return;
	const numero = Number(valor);
	if (!Number.isFinite(numero)) return;
	const el = document.getElementById(id);
	if (el) el.value = String(numero);
	const range = document.getElementById(`range_${id}`);
	if (range) range.value = String(numero);
}

function aplicarConfigSnapshot(d) {
	const m = d.motores || {};
	const mapa = {
		normal_i: m.normal?.izq, normal_d: m.normal?.der,
		ataque_i: m.ataque?.izq, ataque_d: m.ataque?.der,
		pronunciado_i: m.pronunciado?.izq, pronunciado_d: m.pronunciado?.der,
		max_i: m.maximo?.izq, max_d: m.maximo?.der,
		giro_i: m.giro?.izq, giro_d: m.giro?.der
	};
	Object.entries(mapa).forEach(([id, valor]) => setFormValue(id, valor));

	const t = d.tiempos || {};
	setFormValue('memoria_CT', t.tof_corto_plazo);
	setFormValue('memoria_LT', t.tof_largo_plazo);
	setFormValue('retroceso', t.retroceso);
	setFormValue('recta_estrella', t.recta_star);
	setFormValue('giro_estrella', t.giro_star);

	const s = d.sensores || {};
	setFormValue('distancia_maxima', s.dist_max_mm);
	setFormValue('umbral_color', s.umbral_color);

	const sys = d.sistema || {};
	setFormValue('monitor', sys.monitor);
	setFormValue('estrategia', sys.estrategia);
}

function actualizarEstop() {
	const activo = telemetryState.fsm.estop === true;
	const btnEstop = document.getElementById('btn-estop');
	const btnResume = document.getElementById('btn-resume');
	if (btnEstop) btnEstop.classList.toggle('activo', activo);
	if (btnResume) btnResume.hidden = !activo;
	actualizarBotonSync();
}

function manejarAck(d) {
	const id = String(d.request_id ?? '');
	const pendiente = solicitudes.get(id);
	solicitudes.delete(id);
	const comando = d.command || pendiente?.tipo || '';
	if (comando === 'ESTOP') {
		telemetryState.fsm.estop = true;
		actualizarEstop();
		const pwm = Array.isArray(d.pwm_objetivo) ? d.pwm_objetivo.join(' / ') : '--';
		mostrarToast(`STOP activo. PWM objetivo: ${pwm}`, 'danger');
	} else if (comando === 'RESUME') {
		telemetryState.fsm.estop = false;
		actualizarEstop();
		mostrarToast('RESUME aplicado.', 'safe');
	} else if (comando === 'SET_CONFIG') {
		mostrarToast(d.reboot ? 'Configuración guardada. El robot se reinicia…' : 'Configuración guardada.', 'safe');
	} else if (comando === 'SAVE_PROFILE') {
		const btn = document.getElementById('btn-save-nvs');
		if (btn) btn.disabled = false;
		mostrarToast('Perfil guardado.', 'safe');
	} else if (comando === 'DELETE_PROFILE') {
		mostrarToast('Perfil eliminado.', 'safe');
	} else if (comando === 'SYNC_START') {
		mostrarToast('Sincronización iniciada…', 'warning');
	} else {
		mostrarToast('Orden confirmada.', 'safe');
	}
}

function manejarError(d) {
	const id = String(d.request_id ?? '');
	solicitudes.delete(id);
	const btn = document.getElementById('aplicar');
	if (btn) btn.disabled = false;
	const btnSave = document.getElementById('btn-save-nvs');
	if (btnSave) btnSave.disabled = false;
	const campo = d.field ? ` [${d.field}]` : '';
	mostrarToast(`${d.code || 'ERROR'}: ${d.message || 'orden rechazada'}${campo}`, 'warning');
}

function construirPayloadPerfil() {
	const config = construirPayload();
	delete config.sistema.modo;
	return config;
}

function perfilSeleccionado() {
	const select = document.getElementById('nvs-select');
	return select ? select.value : '';
}

function actualizarListaPerfiles(d) {
	const capacidad = Number(d.capacity);
	if (Number.isFinite(capacidad) && capacidad > 0) {
		profilesState.capacity = capacidad;
	}
	profilesState.names = Array.isArray(d.names) ? d.names.filter(n => typeof n === 'string') : [];
	const contador = document.getElementById('perfil-contador');
	if (contador) contador.textContent = `${profilesState.names.length}/${profilesState.capacity}`;
	const select = document.getElementById('nvs-select');
	if (select) {
		const anterior = select.value;
		select.innerHTML = '';
		profilesState.names.forEach(nombre => {
			const opt = document.createElement('option');
			opt.value = nombre;
			opt.textContent = nombre;
			select.appendChild(opt);
		});
		if (profilesState.names.includes(anterior)) {
			select.value = anterior;
		} else if (profilesState.names.length > 0) {
			select.value = profilesState.names[0];
		}
	}
	const hay = profilesState.names.length > 0;
	['btn-load-nvs', 'btn-delete-nvs'].forEach(id => {
		const btn = document.getElementById(id);
		if (btn) btn.disabled = !hay;
	});
}

function enviarPerfilComando(tipo, nombre, extras) {
	if (!ws || ws.readyState !== WebSocket.OPEN) {
		mostrarToast('Sin conexión con el robot.', 'warning');
		return null;
	}
	const request_id = nuevoRequestId();
	solicitudes.set(request_id, { tipo, ts: Date.now() });
	const mensaje = { type: tipo, request_id };
	if (nombre !== undefined && nombre !== null) mensaje.name = nombre;
	if (extras) Object.assign(mensaje, extras);
	ws.send(JSON.stringify(mensaje));
	return request_id;
}

function aplicarPerfil(d) {
	if (d.config) aplicarConfigSnapshot(d.config);
	const input = document.getElementById('perfil-nombre');
	if (input && typeof d.name === 'string') input.value = d.name;
	mostrarToast(`Perfil "${d.name || ''}" cargado en el panel. Pulsa Guardar y Enviar para aplicarlo.`, 'accent');
}

function guardarPerfil() {
	const input = document.getElementById('perfil-nombre');
	let nombre = input ? input.value.trim() : '';
	if (!nombre) nombre = perfilSeleccionado();
	if (!nombre) {
		mostrarToast('Escribe o selecciona un nombre de perfil.', 'warning');
		return;
	}
	const id = enviarPerfilComando('SAVE_PROFILE', nombre, { payload: construirPayloadPerfil() });
	if (id) {
		const btn = document.getElementById('btn-save-nvs');
		if (btn) btn.disabled = true;
		mostrarToast('Guardando perfil…', 'warning');
	}
}

function cargarPerfil() {
	const nombre = perfilSeleccionado();
	if (!nombre) {
		mostrarToast('Selecciona un perfil.', 'warning');
		return;
	}
	enviarPerfilComando('LOAD_PROFILE', nombre);
}

function borrarPerfil() {
	const nombre = perfilSeleccionado();
	if (!nombre) {
		mostrarToast('Selecciona un perfil.', 'warning');
		return;
	}
	if (!confirm(`¿Eliminar el perfil "${nombre}" de la NVS?`)) return;
	enviarPerfilComando('DELETE_PROFILE', nombre);
}

function recargarPerfiles() {
	enviarPerfilComando('LIST_PROFILES');
}

function actualizarBotonSync() {
	const btn = document.getElementById('btn-sync-tig');
	if (!btn) return;
	const activo = telemetryState.sync.state === 'PUBLICANDO'
		|| telemetryState.sync.state === 'ESPERANDO_ACK'
		|| telemetryState.sync.state === 'BORRANDO';
	const hay = telemetryState.storage.matchesList.length > 0;
	const parado = telemetryState.fsm.estop === true;
	btn.disabled = activo || !hay || !telemetryState.mqttConnected || !parado;
	btn.classList.toggle('loading', activo);
	if (!telemetryState.mqttConnected) {
		btn.title = 'MQTT sin conexión';
	} else if (!hay) {
		btn.title = 'No hay combates guardados';
	} else if (!parado) {
		btn.title = 'Activa STOP para sincronizar';
	} else {
		btn.title = '';
	}
}

function actualizarMatchList(d) {
	const lista = Array.isArray(d.matches) ? d.matches : [];
	telemetryState.storage.matchesList = lista.filter(m => m && typeof m.name === 'string');
	telemetryState.storage.matches = telemetryState.storage.matchesList.length;
	const select = document.getElementById('match-select');
	if (select) {
		const anterior = select.value;
		select.innerHTML = '';
		telemetryState.storage.matchesList.forEach(m => {
			const opt = document.createElement('option');
			opt.value = m.name;
			const kb = Number.isFinite(Number(m.bytes)) ? `${(Number(m.bytes) / 1024).toFixed(1)} KB` : '--';
			const resultado = Number(m.result) === 1 ? 'V' : Number(m.result) === 2 ? 'D' : '?';
			opt.textContent = `${m.name} (${kb}, ${resultado})`;
			select.appendChild(opt);
		});
		if (telemetryState.storage.matchesList.some(m => m.name === anterior)) {
			select.value = anterior;
		}
	}
	actualizarBotonSync();
}

function actualizarMqttStatus(d) {
	telemetryState.mqttConnected = d.connected === true;
	const led = document.getElementById('mqtt-led');
	if (led) {
		led.classList.toggle('connected', telemetryState.mqttConnected);
		led.title = telemetryState.mqttConnected ? 'MQTT conectado' : 'MQTT desconectado';
	}
	actualizarBotonSync();
}

function actualizarSyncProgress(d) {
	const anterior = telemetryState.sync.state;
	const sync = telemetryState.sync;
	sync.state = typeof d.state === 'string' ? d.state : 'IDLE';
	sync.match = typeof d.match_id === 'string' ? d.match_id : '';
	sync.chunksSent = numero(d.chunks_sent);
	sync.chunksTotal = numero(d.chunks_total);
	sync.bytesSent = numero(d.bytes_sent);
	sync.bytesTotal = numero(d.bytes_total);
	sync.message = typeof d.message === 'string' ? d.message : '';

	const wrap = document.getElementById('sync-progress');
	const fill = document.getElementById('sync-fill');
	const text = document.getElementById('sync-text');
	if (wrap) wrap.classList.toggle('hidden', sync.state === 'IDLE' && !sync.match);
	let percent = 0;
	if (Number.isFinite(sync.chunksTotal) && sync.chunksTotal > 0 && Number.isFinite(sync.chunksSent)) {
		percent = (sync.chunksSent / sync.chunksTotal) * 100;
	}
	if (fill) fill.style.width = `${Math.min(100, Math.max(0, percent))}%`;
	if (text) {
		const partes = [];
		if (sync.match) partes.push(sync.match);
		partes.push(sync.state);
		if (Number.isFinite(sync.chunksSent) && Number.isFinite(sync.chunksTotal)) {
			partes.push(`${sync.chunksSent}/${sync.chunksTotal} trozos`);
		}
		if (Number.isFinite(sync.bytesSent) && Number.isFinite(sync.bytesTotal)) {
			partes.push(`${(sync.bytesSent / 1024).toFixed(1)}/${(sync.bytesTotal / 1024).toFixed(1)} KB`);
		}
		if (sync.message) partes.push(sync.message);
		text.textContent = partes.join(' · ');
	}
	if (sync.state === 'COMPLETO' && anterior !== 'COMPLETO') {
		mostrarToast('Combate sincronizado y borrado.', 'safe');
		enviarComando('LIST_MATCHES');
	} else if (sync.state === 'ERROR' && anterior !== 'ERROR') {
		mostrarToast(`Sync: ${sync.message || 'error'}`, 'warning');
		enviarComando('LIST_MATCHES');
	}
	actualizarBotonSync();
}

function enviarComando(tipo, extras) {
	if (!ws || ws.readyState !== WebSocket.OPEN) {
		mostrarToast('Sin conexión con el robot.', 'warning');
		return null;
	}
	const request_id = nuevoRequestId();
	solicitudes.set(request_id, { tipo, ts: Date.now() });
	const mensaje = { type: tipo, request_id };
	if (extras) Object.assign(mensaje, extras);
	ws.send(JSON.stringify(mensaje));
	return request_id;
}


// ==========================================
// ACTUALIZAR INTERFAZ
// ==========================================
function updateTelemetryUI() {
	// 1. Sensores ToF
	// bucle que actualiza los ToF
	IDS_TOF.forEach(id => {
		const dist = telemetryState.tof[id];
		const valida = distanciaValida(dist);
		document.getElementById(`dist-${id}`).textContent = valida ? `${dist}` : '--';

		const bar = document.getElementById(`bar-${id}`);
		const maxToF = 1200;
		let percent = valida ? (dist / maxToF) * 100 : 0;
		if (percent > 100) percent = 100;
		bar.style.height = `${percent}%`;

		if (!valida) {
			bar.style.backgroundColor = 'var(--border-color)';
		} else if (dist < 200) {
			bar.style.backgroundColor = 'var(--danger)';
		} else {
			bar.style.backgroundColor = 'var(--accent)';
		}
	});

	// 2. Sensores TCRT (Piso)
	// bucle que actualiza los TCRT
	IDS_TCRT.forEach(id => {
		const el = document.getElementById(`tcrt-${id}`);
		if (telemetryState.tcrt[id] === true) {
			el.classList.add('active');
		} else {
			el.classList.remove('active');
		}
	});

	// 3. Motores PWM y Stall
	// función que actualiza el estado de los motores
	const updateMotor = (side, pwm, stall) => {
		// side: 'l' o 'r', pwm: valor de -1023 a 1023, stall: booleano
		const posBar = document.getElementById(`pwm-${side}-pos`);
		const negBar = document.getElementById(`pwm-${side}-neg`);
		const valText = document.getElementById(`val-pwm-${side}`);
		const stallAlert = document.getElementById(`stall-${side}`);

		valText.textContent = dato(pwm);

		let percent = Number.isFinite(pwm) ? (Math.abs(pwm) / 1023) * 50 : 0;
		if (percent > 50) percent = 50;

		if (Number.isFinite(pwm) && pwm >= 0) {
			posBar.style.height = `${percent}%`;
			negBar.style.height = '0%';
		} else {
			posBar.style.height = '0%';
			negBar.style.height = `${percent}%`;
		}

		if (stall === true) {
			stallAlert.classList.add('active');
			posBar.style.backgroundColor = 'var(--danger)';
			negBar.style.backgroundColor = 'var(--danger)';
		} else {
			stallAlert.classList.remove('active');
			posBar.style.backgroundColor = 'var(--accent)';
			negBar.style.backgroundColor = 'var(--accent)';
		}
	};

	updateMotor('l', telemetryState.motors.left, telemetryState.motors.stallL);
	updateMotor('r', telemetryState.motors.right, telemetryState.motors.stallR);

	// 4. Máquina de Estados
	// actualiza el estado de la FSM
	const stateEl = document.getElementById('fsm-state');
	if (stateEl) {
		const nombre = NOMBRES_ESTADO[telemetryState.fsm.state];
		stateEl.textContent = nombre || '--';
		stateEl.title = nombre || 'Sin dato';
	}

	const strategyEl = document.getElementById('fsm-strategy');
	if (strategyEl) {
		const estrategia = telemetryState.fsm.strategy === 0 ? 'Estrategia 1'
			: telemetryState.fsm.strategy === 1 ? 'Estrategia 2' : '--';
		strategyEl.textContent = estrategia;
		strategyEl.title = estrategia;
	}

	const cycleEl = document.getElementById('fsm-cycletime');
	if (cycleEl) {
		cycleEl.textContent = dato(telemetryState.fsm.cycleTime, ' µs');
	}

	// 5. Almacenamiento LittleFS
	const storageText = document.getElementById('storage-text');
	const storageFill = document.getElementById('storage-fill');
	if (storageText && storageFill) {
		const hayDatos = Number.isFinite(telemetryState.storage.used) && Number.isFinite(telemetryState.storage.total) && telemetryState.storage.total > 0;
		if (hayDatos) {
			const usedKb = (telemetryState.storage.used / 1024).toFixed(1);
			const totalKb = (telemetryState.storage.total / 1024).toFixed(1);
			storageText.textContent = `${usedKb} KB / ${totalKb} KB`;
		} else {
			storageText.textContent = '-- KB / -- KB';
		}

		let percent = hayDatos ? (telemetryState.storage.used / telemetryState.storage.total) * 100 : 0;
		if (percent > 100) percent = 100;

		storageFill.style.width = `${percent}%`;
		storageFill.className = 'storage-fill'; // reset classes
		if (percent > 90) {
			storageFill.classList.add('critical');
		} else if (percent > 75) {
			storageFill.classList.add('warning');
		}
	}

	// 6. Conexión MQTT a TIG
	const mqttLed = document.getElementById('mqtt-led');
	if (mqttLed) {
		if (telemetryState.mqttConnected) {
			mqttLed.classList.add('connected');
			mqttLed.title = "MQTT conectado";
		} else {
			mqttLed.classList.remove('connected');
			mqttLed.title = "MQTT desconectado";
		}
	}

	// 7. Marcador del Combate
	const scoreWins = document.getElementById('score-wins');
	const scoreLosses = document.getElementById('score-losses');
	const matchStatus = document.getElementById('match-status');

	if (scoreWins && scoreLosses && matchStatus) {
		scoreWins.textContent = '--';
		scoreLosses.textContent = '--';
		matchStatus.textContent = "Marcador no disponible";
		matchStatus.className = "match-status";
	}

	// 8. Batería (Conversión ADC a Voltaje en JS)
	const batEl = document.getElementById('battery-monitor');
	if (batEl) {
		const mv = telemetryState.battery.mv;
		if (Number.isFinite(mv) && mv > 0) {
			const volt = (mv / 1000).toFixed(2);
			batEl.textContent = `🔋 ${volt} V`;
			if (volt <= 7.2) {
				batEl.classList.add('critical');
			} else {
				batEl.classList.remove('critical');
			}
		} else {
			batEl.textContent = '🔋 -- V';
			batEl.classList.remove('critical');
		}
	}

	// 9. Panel de Diagnóstico
	const setEl = (id, val, cls) => {
		//lee el valor del elemento
		const el = document.getElementById(id);
		//actualiza el valor y la clase si existe
		if (el) {
			el.textContent = val;
			//valida si hay color de clase que aplicar
			if (cls !== undefined) el.className = `val ${cls}`;
		}
	};

	setEl('diag-evasion', telemetryState.evasion ? "ACTIVO" : "INACTIVO", telemetryState.evasion ? "danger" : "safe");
	setEl('diag-inicio', telemetryState.inicio ? "GO" : "ESPERA", telemetryState.inicio ? "safe" : "warning");
	setEl('diag-wifi', Number.isFinite(telemetryState.wifi) && telemetryState.wifi < 0 ? `${telemetryState.wifi} dBm` : '--');
	setEl('diag-heap', Number.isFinite(telemetryState.heap) ? `${(telemetryState.heap / 1024).toFixed(1)} KB` : '--', Number.isFinite(telemetryState.heap) && telemetryState.heap < 20000 ? "danger" : "safe");

	const totalSec = Number.isFinite(telemetryState.tiempo) ? Math.floor(telemetryState.tiempo / 1000) : null;
	if (totalSec === null) {
		setEl('diag-tiempo', '--');
	} else {
		const h = String(Math.floor(totalSec / 3600)).padStart(2, '0');
		const m = String(Math.floor((totalSec % 3600) / 60)).padStart(2, '0');
		const s = String(totalSec % 60).padStart(2, '0');
		setEl('diag-tiempo', `${h}:${m}:${s}`);
	}

	setEl('diag-drv1', dato(telemetryState.drv.d1));
	setEl('diag-drv2', dato(telemetryState.drv.d2));
	setEl('diag-drv3', dato(telemetryState.drv.d3));
	setEl('diag-drv4', dato(telemetryState.drv.d4));

	IDS_TOF.forEach(id => {
		const t = telemetryState.tofDiag[id];
		setEl(`tof-est-${id}`, dato(t.est), t.est !== null && t.est !== 0 ? "danger" : "safe");
		setEl(`tof-sig-${id}`, dato(t.sig));
		setEl(`tof-amb-${id}`, dato(t.amb));
	});

	actualizarEstop();
}

function actualizarConexion() {
	const el = document.getElementById('ws-status');
	if (!el) return;
	const vivo = telemetryState.conectado && (Date.now() - telemetryState.ultimoPaquete < 1500);
	if (vivo) {
		el.textContent = 'EN VIVO';
		el.className = 'ws-status activo';
	} else if (telemetryState.conectado) {
		el.textContent = 'SIN DATOS';
		el.className = 'ws-status espera';
	} else {
		el.textContent = 'RECONECTANDO';
		el.className = 'ws-status perdido';
	}
}

setInterval(actualizarConexion, 500);

const numero = valor => Number.isFinite(valor) ? valor : null;

function aplicarHello(d) {
	if (d.storage) {
		telemetryState.storage.used = numero(d.storage.used_bytes);
		telemetryState.storage.total = numero(d.storage.total_bytes);
		telemetryState.storage.matches = numero(d.storage.matches);
	}
	if (d.mqtt) {
		telemetryState.mqttConnected = d.mqtt.connected === true;
	}
	if (typeof d.estop === 'boolean') {
		telemetryState.fsm.estop = d.estop;
	}
	actualizarBotonSync();
	updateTelemetryUI();
}

function aplicarTelemetria(d) {
	const tofDist = Array.isArray(d.tof?.distance_mm) ? d.tof.distance_mm : [];
	const tofEst = Array.isArray(d.tof?.status) ? d.tof.status : [];
	const tofSig = Array.isArray(d.tof?.signal_raw) ? d.tof.signal_raw : [];
	const tofAmb = Array.isArray(d.tof?.ambient_raw) ? d.tof.ambient_raw : [];

	IDS_TOF.forEach((id, i) => {
		telemetryState.tof[id] = numero(tofDist[i]);
		telemetryState.tofDiag[id].est = numero(tofEst[i]);
		telemetryState.tofDiag[id].sig = numero(tofSig[i]);
		telemetryState.tofDiag[id].amb = numero(tofAmb[i]);
	});

	const blanco = Array.isArray(d.tcrt?.line_white) ? d.tcrt.line_white : [];
	IDS_TCRT.forEach((id, i) => {
		telemetryState.tcrt[id] = typeof blanco[i] === 'boolean' ? blanco[i] : null;
	});

	telemetryState.motors.left = numero(d.motors?.target_left);
	telemetryState.motors.right = numero(d.motors?.target_right);
	telemetryState.motors.stallL = typeof d.motors?.stall_left === 'boolean' ? d.motors.stall_left : null;
	telemetryState.motors.stallR = typeof d.motors?.stall_right === 'boolean' ? d.motors.stall_right : null;

	telemetryState.fsm.state = numero(d.fsm?.state);
	telemetryState.fsm.strategy = numero(d.fsm?.strategy);
	telemetryState.fsm.cycleTime = numero(d.fsm?.cycle_us);
	telemetryState.fsm.estop = d.fsm?.estop === true;
	telemetryState.evasion = d.fsm?.evasion === true;
	telemetryState.inicio = d.fsm?.started === true;

	const drv = Array.isArray(d.drv_raw) ? d.drv_raw : [];
	telemetryState.drv.d1 = numero(drv[0]);
	telemetryState.drv.d2 = numero(drv[1]);
	telemetryState.drv.d3 = numero(drv[2]);
	telemetryState.drv.d4 = numero(drv[3]);

	telemetryState.battery.raw = numero(d.battery?.raw);
	telemetryState.battery.mv = numero(d.battery?.mv);
	telemetryState.wifi = numero(d.system?.rssi_dbm);
	telemetryState.heap = numero(d.system?.heap_bytes);
	telemetryState.tiempo = numero(d.system?.uptime_ms);

	if (d.recording) {
		telemetryState.storage.recording = d.recording.active === true;
		telemetryState.storage.samples = numero(d.recording.samples);
		telemetryState.storage.overflow = d.recording.overflow === true;
	}

	telemetryState.ultimoPaquete = Date.now();
	updateTelemetryUI();
}

// ==========================================
// WEBSOCKET
// ==========================================
let ws = null;
function initWebSocket() {
	const gateway = `ws://${window.location.hostname}/ws`;
	ws = new WebSocket(gateway);

	ws.onopen = () => {
		telemetryState.conectado = true;
		telemetryState.ultimoPaquete = Date.now();
		const btn = document.getElementById('aplicar');
		if (btn) btn.disabled = false;
		actualizarConexion();
		ws.send(JSON.stringify({ type: 'GET_CONFIG', request_id: nuevoRequestId() }));
		ws.send(JSON.stringify({ type: 'LIST_PROFILES', request_id: nuevoRequestId() }));
		ws.send(JSON.stringify({ type: 'LIST_MATCHES', request_id: nuevoRequestId() }));
	};

	ws.onclose = () => {
		telemetryState.conectado = false;
		solicitudes.clear();
		actualizarConexion();
		setTimeout(initWebSocket, 2000);
	};

	ws.onmessage = (event) => {
		try {
			const data = JSON.parse(event.data);
			if (data.type === 'TELEMETRY') {
				aplicarTelemetria(data);
			} else if (data.type === 'HELLO') {
				aplicarHello(data);
			} else if (data.type === 'CONFIG_SNAPSHOT') {
				aplicarConfigSnapshot(data);
			} else if (data.type === 'PROFILE_LIST') {
				actualizarListaPerfiles(data);
			} else if (data.type === 'PROFILE_SNAPSHOT') {
				aplicarPerfil(data);
			} else if (data.type === 'MATCH_LIST') {
				actualizarMatchList(data);
			} else if (data.type === 'SYNC_PROGRESS') {
				actualizarSyncProgress(data);
			} else if (data.type === 'MQTT_STATUS') {
				actualizarMqttStatus(data);
			} else if (data.type === 'ACK') {
				manejarAck(data);
			} else if (data.type === 'ERROR') {
				manejarError(data);
			}
		} catch (e) {
			console.error('Error parseando JSON:', e);
		}
	};
}

// ==========================================
// UX DEL FORMULARIO Y AJAX/WEBSOCKET
// ==========================================
function setupFormUX() {
	const form = document.getElementById('configuracion');

	// Sliders
	document.querySelectorAll('.slider-group').forEach(group => {
		const range = group.querySelector('input[type="range"]');
		const num = group.querySelector('input[type="number"]');
		if (range && num) {
			range.addEventListener('input', () => { num.value = range.value; });
			num.addEventListener('input', () => { range.value = num.value; });
		}
	});

	document.querySelectorAll('[data-pendiente]').forEach(bloque => {
		bloque.querySelectorAll('input, select, button').forEach(el => {
			el.disabled = true;
			el.title = 'No implementado todavía';
		});
	});

	const selectModo = document.getElementById('modo');
	if (selectModo) {
		selectModo.value = '1';
	}

	if (form) {
		form.addEventListener('submit', (e) => {
			e.preventDefault();
			const payload = construirPayload();
			if (payload.sistema.modo === 1) {
				const continuar = confirm('Se guardará en modo Combate y la web se desactivará. Para recuperarla, mantén INI presionado al arrancar. ¿Continuar?');
				if (!continuar) return;
			}
			const btn = document.getElementById('aplicar');
			if (btn) btn.disabled = true;
			const id = enviarOrden('SET_CONFIG', payload);
			if (!id) {
				if (btn) btn.disabled = false;
				return;
			}
			mostrarToast('Guardando configuración…', 'warning');
		});
	}

	// TIG Sync
	const btnTig = document.getElementById('btn-sync-tig');
	if (btnTig) {
		btnTig.addEventListener('click', () => {
			const select = document.getElementById('match-select');
			const match = select ? select.value : '';
			if (!match) {
				mostrarToast('Selecciona un combate.', 'warning');
				return;
			}
			if (enviarComando('SYNC_START', { match_id: match })) {
				btnTig.disabled = true;
				mostrarToast('Sincronización iniciada…', 'warning');
			}
		});
	}

	// E-STOP
	const btnEstop = document.getElementById('btn-estop');
	if (btnEstop) {
		btnEstop.addEventListener('click', () => {
			if (enviarOrden('ESTOP')) {
				mostrarToast('Enviando STOP…', 'warning');
			}
		});
	}

	const btnResume = document.getElementById('btn-resume');
	if (btnResume) {
		btnResume.addEventListener('click', () => {
			if (enviarOrden('RESUME')) {
				mostrarToast('Enviando RESUME…', 'warning');
			}
		});
	}

	// PERFILES NVS
	const btnSaveNvs = document.getElementById('btn-save-nvs');
	if (btnSaveNvs) btnSaveNvs.addEventListener('click', guardarPerfil);

	const btnDeleteNvs = document.getElementById('btn-delete-nvs');
	if (btnDeleteNvs) btnDeleteNvs.addEventListener('click', borrarPerfil);

	const btnRefreshNvs = document.getElementById('btn-refresh-nvs');
	if (btnRefreshNvs) btnRefreshNvs.addEventListener('click', recargarPerfiles);

	const btnLoadNvs = document.getElementById('btn-load-nvs');
	if (btnLoadNvs) btnLoadNvs.addEventListener('click', cargarPerfil);

	const nvsSelect = document.getElementById('nvs-select');
	if (nvsSelect) {
		nvsSelect.addEventListener('change', () => {
			const input = document.getElementById('perfil-nombre');
			if (input) input.value = nvsSelect.value;
		});
	}

	// EXPORTAR PERFIL
	const btnExport = document.getElementById('btn-export');
	if (btnExport) {
		btnExport.addEventListener('click', () => {
			const input = document.getElementById('perfil-nombre');
			let nombre = input ? input.value.trim() : '';
			if (!nombre) nombre = perfilSeleccionado();
			if (!nombre) nombre = 'perfil_sumo';
			const sobre = {
				type: 'perfil_sumo',
				version: 1,
				name: nombre,
				config: construirPayloadPerfil()
			};
			const blob = new Blob([JSON.stringify(sobre, null, 2)], { type: 'application/json' });
			const url = URL.createObjectURL(blob);
			const downloadAnchorNode = document.createElement('a');
			downloadAnchorNode.setAttribute("href", url);
			downloadAnchorNode.setAttribute("download", `${nombre.replace(/[^a-zA-Z0-9_-]+/g, '_') || 'perfil_sumo'}.json`);
			document.body.appendChild(downloadAnchorNode);
			downloadAnchorNode.click();
			downloadAnchorNode.remove();
			setTimeout(() => URL.revokeObjectURL(url), 1000);
			mostrarToast('Perfil exportado.', 'safe');
		});
	}

	// IMPORTAR PERFIL A NVS
	const btnImport = document.getElementById('btn-import');
	const fileImport = document.getElementById('file-import');
	if (btnImport && fileImport) {
		btnImport.addEventListener('click', () => fileImport.click());
	}
	if (fileImport) {
		fileImport.addEventListener('change', (event) => {
			const file = event.target.files[0];
			if (!file) return;

			const reader = new FileReader();
			reader.onload = (e) => {
				let datos;
				try {
					datos = JSON.parse(e.target.result);
				} catch (err) {
					console.error('Error parseando JSON', err);
					alert('Archivo JSON inválido');
					return;
				}
				const esSobre = datos && datos.type === 'perfil_sumo' && datos.config && typeof datos.config === 'object';
				const config = esSobre ? datos.config : datos;
				if (!config || typeof config !== 'object' || Array.isArray(config)) {
					alert('El archivo no contiene una configuración válida.');
					return;
				}
				let nombre = esSobre && typeof datos.name === 'string' ? datos.name.trim() : '';
				if (!nombre) {
					nombre = file.name.replace(/\.json$/i, '').replace(/[^a-zA-Z0-9 _-]+/g, '_').slice(0, 24).trim() || 'perfil_importado';
				}
				if (!confirm(`¿Guardar el perfil "${nombre}" en la NVS del robot?`)) return;
				const id = enviarPerfilComando('SAVE_PROFILE', nombre, { payload: config });
				if (id) mostrarToast('Importando perfil…', 'warning');
			};
			reader.readAsText(file);
			fileImport.value = "";
		});
	}
}

initWebSocket();
setupFormUX();
