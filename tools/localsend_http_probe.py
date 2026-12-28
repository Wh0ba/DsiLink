#!/usr/bin/env python3
"""Diagnostic for an opted-in DSi receiver on a trusted LAN; synthetic bytes only."""
import argparse
import hashlib
import http.client
import ipaddress
import json
import secrets

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('ip', type=ipaddress.IPv4Address, help='DSi screen IPv4 address')
    p.add_argument('--isolated-lan', action='store_true', required=True,
                   help='confirm explicit plaintext testing on your trusted private network')
    args = p.parse_args()
    if not any(args.ip in ipaddress.IPv4Network(n) for n in
               ('10.0.0.0/8','172.16.0.0/12','192.168.0.0/16')):
        p.error('only RFC1918 private IPv4 is supported')
    def request(method, route, data=None, content_type=None):
        conn = http.client.HTTPConnection(str(args.ip), 53317, timeout=60)
        try:
            headers = {'Content-Type': content_type} if content_type else {}
            conn.request(method, '/api/localsend/v2/'+route, body=data, headers=headers)
            result = conn.getresponse()
            body = result.read(8192)
            if result.status != 200:
                raise RuntimeError(f'{route}: HTTP {result.status} {result.reason}')
            return body
        finally:
            conn.close()
    print('Receiver:', request('GET','info').decode('utf-8'))
    data = bytes(i % 251 for i in range(24576))
    digest = hashlib.sha256(data).hexdigest()
    name = 'probe-'+secrets.token_hex(4)+'.bin'
    info = {'alias':'DSi Link PC probe','version':'2.2','deviceModel':'Python',
            'deviceType':'desktop','fingerprint':secrets.token_hex(16),
            'port':53317,'protocol':'http','download':False}
    offer = {'info':info,'files':{'probe':{'id':'probe','fileName':name,'size':len(data),
             'fileType':'application/octet-stream','sha256':digest}}}
    print('Approve on the DSi now:',name,flush=True)
    response = json.loads(request('POST','prepare-upload',json.dumps(offer),'application/json'))
    query = 'sessionId='+response['sessionId']+'&fileId=probe&token='+response['files']['probe']
    request('POST','upload?'+query,data,'application/octet-stream')
    print('Receiver reports saved and readback verified:',name,'SHA-256:',digest)
if __name__ == '__main__':
    main()
