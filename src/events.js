const subscribers = new Set();

export function subscribe(res) {
  res.writeHead(200, {
    'Content-Type': 'text/event-stream',
    'Cache-Control': 'no-cache',
    Connection: 'keep-alive',
  });
  res.write(': connected\n\n');

  const client = { res };
  subscribers.add(client);

  res.on('close', () => {
    subscribers.delete(client);
  });
}

export function broadcastReceipt(receipt) {
  const payload = JSON.stringify(receipt);
  const message = `event: receipt\ndata: ${payload}\n\n`;
  for (const client of subscribers) {
    try {
      client.res.write(message);
    } catch {
      subscribers.delete(client);
    }
  }
}
